/// @file process_posix.cc
/// @brief Starting programs on Linux and macOS, and this one again (spec 026
/// T029; shared since spec 028 T010).
///
/// posix_spawn, each argument one argv entry. A child is waited for on a
/// detached thread, so a program started from here leaves no zombie behind
/// while KaiwaLens runs on.

#include "kaiwa/platform/process.hh"
#include "posix_internal.hh"
#include "util/self_path.hh"

#include <cstdint>
#include <cerrno>
#include <filesystem>
#include <spawn.h>
#include <sys/wait.h>
#include <system_error>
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
        // macOS 26 renamed it to POSIX 2024's name and deprecated the _np
        // one; glibc has only the _np name.
#if defined(__APPLE__) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000
        posix_spawn_file_actions_addchdir(&actions, workingDir.c_str());
#else
        posix_spawn_file_actions_addchdir_np(&actions, workingDir.c_str());
#endif
    }
    pid_t pid = 0;
    const int32_t error = posix_spawn(&pid, path.c_str(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error != 0)
    {
        g_lastError = std::generic_category().message(error);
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
    if (const char *image = Posix::environment("APPIMAGE"); image != nullptr && image[0] == '/')
    {
        return image;
    }
    return Util::selfPath().string();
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

bool openFolder(const std::string &folder)
{
    // The desktop's own file manager, whichever it is: Finder through open
    // on macOS, xdg-open elsewhere, found on PATH, which posix_spawn alone
    // does not search.
#if defined(__APPLE__)
    char program[] = "open";
#else
    char program[] = "xdg-open";
#endif
    std::string target = folder;
    char *argv[] = {program, target.data(), nullptr};
    pid_t pid = 0;
    const int32_t error = posix_spawnp(&pid, program, nullptr, nullptr, argv, environ);
    if (error != 0)
    {
        g_lastError = std::generic_category().message(error);
        LOG_INFO("Process: could not open {} ({})\n", folder, g_lastError);
        return false;
    }
    std::thread([pid] { ::waitpid(pid, nullptr, 0); }).detach();
    g_lastError.clear();
    return true;
}

std::string lastError()
{
    return g_lastError;
}

void exitNow(int32_t code)
{
    ::_exit(code);
}

} // namespace Process

ServiceChoice Posix::processChoice()
{
    return {"Process", "posix-spawn", ServiceState::Ready, {}};
}

} // namespace Kaiwa::Platform
