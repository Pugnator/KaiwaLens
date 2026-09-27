/// @file process_posix.cc
/// @brief Starting programs on Linux, and this one again (spec 026 T029).
///
/// posix_spawn, each argument one argv entry. A child is waited for on a
/// detached thread, so the game started from the tray leaves no zombie
/// behind while KaiwaLens runs on.

#include "kaiwa/platform/process.hpp"
#include "linux_internal.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#include "logger/log.hpp"

extern char **environ;

namespace Kaiwa::Platform
{

namespace Process
{

namespace
{
std::string g_lastError;

bool start(const std::string &path, const std::vector<std::string> &args, const std::string &workingDir)
{
    std::vector<char *> argv;
    argv.push_back(const_cast<char *>(path.c_str()));
    for (const auto &arg : args)
    {
        argv.push_back(const_cast<char *>(arg.c_str()));
    }
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (!workingDir.empty())
    {
        posix_spawn_file_actions_addchdir_np(&actions, workingDir.c_str());
    }
    pid_t pid = 0;
    const int error = posix_spawn(&pid, path.c_str(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error != 0)
    {
        g_lastError = std::strerror(error);
        LOG_INFO("Process: could not start {} ({})\n", path, g_lastError);
        return false;
    }
    std::thread([pid] { ::waitpid(pid, nullptr, 0); }).detach();
    g_lastError.clear();
    return true;
}
} // namespace

std::string selfPath()
{
    // Inside an AppImage, /proc/self/exe is the binary in the mounted image,
    // which is gone once this process ends: the image itself is $APPIMAGE.
    if (const char *image = std::getenv("APPIMAGE"); image != nullptr && image[0] == '/')
    {
        return image;
    }
    std::error_code ec;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : self.string();
}

bool launch(const std::string &path, const std::vector<std::string> &args)
{
    return start(path, args, {});
}

bool relaunchSelf(const std::vector<std::string> &args)
{
    const std::string self = selfPath();
    if (self.empty())
    {
        g_lastError = "cannot tell which file this program was started from";
        return false;
    }
    return start(self, args, std::filesystem::path(self).parent_path().string());
}

std::string findProgram(const std::string &binary, const std::string &package, std::vector<std::string> &looked)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const char *image = std::getenv("APPIMAGE");
    if (image == nullptr || image[0] != '/')
    {
        // A build tree or an unpacked copy: beside this binary.
        const fs::path candidate = fs::read_symlink("/proc/self/exe", ec).parent_path() / binary;
        looked.push_back(candidate.string());
        return fs::exists(candidate, ec) ? candidate.string() : std::string();
    }
    // Packages: <package>-<version>-x86_64.AppImage. With several, the last
    // in name order - a single copy is the normal case.
    const auto search = [&](const fs::path &dir) -> std::string
    {
        looked.push_back((dir / (package + "*.AppImage")).string());
        std::string best;
        for (const auto &entry : fs::directory_iterator(dir, ec))
        {
            const std::string name = entry.path().filename().string();
            if (name.rfind(package, 0) == 0 && name.size() > 9 && name.substr(name.size() - 9) == ".AppImage" &&
                entry.path().string() > best)
            {
                best = entry.path().string();
            }
        }
        return best;
    };
    if (std::string found = search(fs::path(image).parent_path()); !found.empty())
    {
        return found;
    }
    const char *home = std::getenv("HOME");
    if (home != nullptr && *home != '\0')
    {
        return search(fs::path(home) / "Applications");
    }
    return {};
}

std::string lastError()
{
    return g_lastError;
}

void exitNow(int code)
{
    ::_exit(code);
}

} // namespace Process

ServiceChoice Linux::processChoice()
{
    return {"Process", "posix-spawn", ServiceState::Ready, {}};
}

} // namespace Kaiwa::Platform
