/**
 * @file scratch.cc
 * @brief Transient download files, and the rules that empty them. See the header.
 */

#include "update/scratch.hpp"

#include "logger/log.hpp"

#include <atomic>
#include <charconv>
#include <format>
#include <fstream>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace Scratch
{
namespace
{
/// This thread's innermost live Job, or null.
thread_local const fs::path *t_current = nullptr;

/// Unique suffixes for job folders and files. Process-wide, so two threads
/// asking at once cannot collide inside the same process folder.
std::atomic<unsigned long long> g_counter{0};

/// Whether mine() was ever created, so exit does not create it only to
/// delete it.
std::atomic<bool> g_mineCreated{false};

unsigned long currentPid()
{
#ifdef _WIN32
    return static_cast<unsigned long>(GetCurrentProcessId());
#else
    return static_cast<unsigned long>(getpid());
#endif
}

/// Whether @p pid names a running process. When unsure, say yes: the cost
/// of a wrong "alive" is a folder cleaned one start later, the cost of a
/// wrong "dead" is deleting a download out from under a running program.
bool processAlive(unsigned long pid)
{
#ifdef _WIN32
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (process == nullptr)
    {
        // Access denied means it exists and is simply not ours to open.
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    const bool alive = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return alive;
#else
    return kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}

std::uint64_t sizeOf(const fs::path &path)
{
    std::uint64_t total = 0;
    std::error_code ec;
    if (fs::is_regular_file(path, ec))
    {
        return static_cast<std::uint64_t>(fs::file_size(path, ec));
    }
    for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec))
    {
        std::error_code sizeEc;
        if (it->is_regular_file(sizeEc))
        {
            total += static_cast<std::uint64_t>(it->file_size(sizeEc));
        }
    }
    return total;
}

/// The folder a new file goes into: the current Job's, else mine().
fs::path currentFolder()
{
    if (t_current != nullptr && !t_current->empty())
    {
        return *t_current;
    }
    return mine();
}
} // namespace

fs::path root()
{
    std::error_code ec;
    const fs::path temp = fs::temp_directory_path(ec);
    if (ec || temp.empty())
    {
        return {};
    }
    return temp / "KaiwaLens";
}

fs::path mine()
{
    const fs::path base = root();
    if (base.empty())
    {
        return {};
    }
    const fs::path folder = base / std::to_string(currentPid());
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec)
    {
        return {};
    }
    g_mineCreated.store(true);
    return folder;
}

Job::Job(std::string_view name) : previous_(t_current)
{
    const fs::path parent = mine();
    if (!parent.empty())
    {
        path_ = parent / std::format("{}-{}", name, g_counter.fetch_add(1));
        std::error_code ec;
        fs::create_directories(path_, ec);
        if (ec)
        {
            path_.clear();
        }
    }
    t_current = &path_;
}

Job::~Job()
{
    t_current = previous_;
    if (path_.empty())
    {
        return;
    }
    std::error_code ec;
    fs::remove_all(path_, ec);
    if (ec)
    {
        // Something still has a file open. The exit release or the next
        // start's sweep gets it; a failed cleanup is never worth failing
        // the job that already succeeded.
        LOG_DEBUG("Scratch: could not remove {} yet ({})\n", path_.string(), ec.message());
    }
}

std::string newFile(std::string_view prefix)
{
    const fs::path folder = currentFolder();
    if (folder.empty())
    {
        return {};
    }
    const fs::path file = folder / std::format("{}-{}.tmp", prefix, g_counter.fetch_add(1));
    std::ofstream create(file, std::ios::binary);
    if (!create)
    {
        return {};
    }
    return file.string();
}

SweepReport sweep(const fs::path &under)
{
    SweepReport report;
    std::error_code ec;
    if (under.empty() || !fs::is_directory(under, ec))
    {
        return report;
    }

    const unsigned long self = currentPid();
    for (fs::directory_iterator it(under, ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string name = it->path().filename().string();
        unsigned long pid = 0;
        const auto [ptr, err] = std::from_chars(name.data(), name.data() + name.size(), pid);
        const bool processFolder = err == std::errc() && ptr == name.data() + name.size();

        // A folder named for a process that still runs belongs to it -
        // including this one, and including a Kotoba Battle started from
        // the same install that is downloading right now.
        if (processFolder && (pid == self || processAlive(pid)))
        {
            continue;
        }

        // Anything else here is ours by construction - nothing but this
        // module writes under root() - so a stray entry is debris too.
        const std::uint64_t bytes = sizeOf(it->path());
        std::error_code removeEc;
        fs::remove_all(it->path(), removeEc);
        if (removeEc || fs::exists(it->path(), removeEc))
        {
            ++report.busy;
            continue;
        }
        ++report.folders;
        report.bytes += bytes;
    }

    if (report.folders != 0 || report.busy != 0)
    {
        LOG_INFO("Scratch: removed {} leftover folder(s), {:.1f} MB, from processes no longer running"
                 "{}\n",
                 report.folders, static_cast<double>(report.bytes) / (1024.0 * 1024.0),
                 report.busy != 0 ? std::format("; {} still in use, left for next time", report.busy) : "");
    }
    return report;
}

SweepReport sweep()
{
    return sweep(root());
}

void releaseMine()
{
    if (!g_mineCreated.load())
    {
        return;
    }
    const fs::path base = root();
    if (base.empty())
    {
        return;
    }
    std::error_code ec;
    fs::remove_all(base / std::to_string(currentPid()), ec);
}

} // namespace Scratch
