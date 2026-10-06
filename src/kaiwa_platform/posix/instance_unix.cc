/// @file instance_unix.cc
/// @brief One running copy per login on Linux and macOS, and the command
/// channel a second start forwards to (spec 026 T029,
/// contracts/command-channel.md; shared since spec 028 T010).
///
/// The lock is flock on <dir>/lock, the channel an AF_UNIX socket at
/// <dir>/cmd created by the lock's holder. It needs no window, so it lives
/// in kaiwa_platform_core and cpp_tests can run two of everything.

#include "instance_unix.hh"
#include "posix_internal.hh"

#include "kaiwa/platform/events.hh"

#include <cstdint>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <system_error>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <climits>
#endif

namespace Kaiwa::Platform
{

namespace Posix
{

namespace
{
namespace fs = std::filesystem;

constexpr std::size_t kMaxLine = 1024;

std::string errorText(const char *what)
{
    return std::string(what) + ": " + std::generic_category().message(errno);
}

/// <appId>/<session>, each 0700 and ours: the socket and the lock are this
/// user's business only. Under /tmp another user could have made the
/// folder first; then it is refused, not used.
bool makePrivateDir(const fs::path &dir, std::string &error)
{
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec)
    {
        error = "cannot create " + dir.string() + ": " + ec.message();
        return false;
    }
    for (const fs::path &p : {dir.parent_path(), dir})
    {
        struct stat st{};
        if (::lstat(p.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid())
        {
            error = p.string() + " is not a folder of ours";
            return false;
        }
        ::chmod(p.c_str(), 0700);
    }
    return true;
}

bool fillAddress(const fs::path &path, sockaddr_un &address)
{
    std::memset(&address, 0, sizeof address);
    address.sun_family = AF_UNIX;
    const std::string text = path.string();
    if (text.size() >= sizeof address.sun_path)
    {
        return false;
    }
    std::memcpy(address.sun_path, text.c_str(), text.size() + 1);
    return true;
}

/// Read until a newline, the size limit, EOF or @p timeoutMs.
std::string readLine(int32_t fd, int32_t timeoutMs)
{
    std::string line;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    char buffer[256];
    while (line.size() <= kMaxLine && (line.empty() || line.back() != '\n'))
    {
        const auto left =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0)
        {
            break;
        }
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, static_cast<int32_t>(left)) <= 0)
        {
            break;
        }
        const ssize_t got = ::read(fd, buffer, sizeof buffer);
        if (got <= 0)
        {
            break;
        }
        line.append(buffer, static_cast<std::size_t>(got));
    }
    return line;
}

/// Linux's SOCK_CLOEXEC, pipe2 and accept4 set the flag in the same call;
/// Darwin has none of them, so the flag follows the call there. Nothing is
/// started between the two on these threads.
bool closeOnExec(int32_t fd)
{
    return fd >= 0 && ::fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
}

int32_t streamSocket()
{
#if defined(SOCK_CLOEXEC)
    return ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
#else
    const int32_t fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd >= 0)
    {
        closeOnExec(fd);
        // A peer that hung up must not kill the program with SIGPIPE:
        // Darwin has no MSG_NOSIGNAL, and says so per socket instead.
        const int32_t on = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    }
    return fd;
#endif
}

#if defined(MSG_NOSIGNAL)
constexpr int32_t kSendFlags = MSG_NOSIGNAL;
#else
constexpr int32_t kSendFlags = 0; // SO_NOSIGPIPE on the socket instead (streamSocket, answer)
#endif

void writeAll(int32_t fd, const std::string &text)
{
    std::size_t sent = 0;
    while (sent < text.size())
    {
        const ssize_t n = ::send(fd, text.data() + sent, text.size() - sent, kSendFlags);
        if (n <= 0)
        {
            return;
        }
        sent += static_cast<std::size_t>(n);
    }
}
} // namespace

std::filesystem::path instanceDir(const std::string &appId, const std::function<const char *(const char *)> &getenv,
                                  uint32_t uid)
{
    const auto value = [&getenv](const char *name) -> std::string
    {
        const char *v = getenv ? getenv(name) : nullptr;
        return v != nullptr ? std::string(v) : std::string();
    };
    std::string session = value("XDG_SESSION_ID");
    // It names a folder: nothing that could climb out of it.
    if (session.empty() || session.find('/') != std::string::npos || session == "." || session == "..")
    {
        session = "default";
    }
    const std::string runtime = value("XDG_RUNTIME_DIR");
    if (!runtime.empty() && runtime[0] == '/')
    {
        return fs::path(runtime) / appId / session;
    }
#if defined(__APPLE__)
    // macOS has no runtime directory: the per-user temporary folder, which
    // only this user can enter (spec 028 R13). Beside kaiwa_core's scratch
    // root <temp>/<appId>, never in it: its sweep removes whatever is not
    // named for a running process, and took the lock with it.
    char temp[PATH_MAX];
    if (const std::size_t n = ::confstr(_CS_DARWIN_USER_TEMP_DIR, temp, sizeof temp); n > 0 && n <= sizeof temp)
    {
        return fs::path(temp) / (appId + "-runtime") / session;
    }
#endif
    return fs::path("/tmp") / (appId + "-" + std::to_string(uid)) / session;
}

// ── InstanceLock ─────────────────────────────────────────────────────

InstanceLock::~InstanceLock()
{
    release();
}

bool InstanceLock::tryAcquire(const std::filesystem::path &lockFile)
{
    release();
    if (!makePrivateDir(lockFile.parent_path(), error_))
    {
        return false;
    }
    const int32_t fd = ::open(lockFile.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0)
    {
        error_ = errorText(lockFile.c_str());
        return false;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0)
    {
        error_ = errno == EWOULDBLOCK ? std::string("held by another copy") : errorText("flock");
        ::close(fd);
        return false;
    }
    fd_ = fd;
    error_.clear();
    return true;
}

void InstanceLock::release()
{
    if (fd_ >= 0)
    {
        ::close(fd_); // closing the last descriptor drops the flock
        fd_ = -1;
    }
}

// ── CommandServer ────────────────────────────────────────────────────

CommandServer::~CommandServer()
{
    stop();
}

bool CommandServer::start(const std::filesystem::path &socketPath, uint32_t expectedUid, Handler handler)
{
    stop();
    sockaddr_un address{};
    if (!fillAddress(socketPath, address))
    {
        error_ = "socket path too long: " + socketPath.string();
        return false;
    }
    if (!makePrivateDir(socketPath.parent_path(), error_))
    {
        return false;
    }
    // A socket left by a copy that crashed: the lock says it is ours now.
    ::unlink(socketPath.c_str());

    listenFd_ = streamSocket();
    if (listenFd_ < 0)
    {
        error_ = errorText("socket");
        return false;
    }
    if (::bind(listenFd_, reinterpret_cast<sockaddr *>(&address), sizeof address) != 0 ||
        ::chmod(socketPath.c_str(), 0600) != 0 || ::listen(listenFd_, 8) != 0 || ::pipe(wakeFd_) != 0 ||
        !closeOnExec(wakeFd_[0]) || !closeOnExec(wakeFd_[1]))
    {
        error_ = errorText(socketPath.c_str());
        stop();
        return false;
    }
    path_ = socketPath;
    expectedUid_ = expectedUid;
    handler_ = std::move(handler);
    thread_ = std::thread([this] { serve(); });
    error_.clear();
    return true;
}

void CommandServer::stop()
{
    if (thread_.joinable())
    {
        const char wake = 'x';
        [[maybe_unused]] const ssize_t n = ::write(wakeFd_[1], &wake, 1);
        thread_.join();
    }
    for (int32_t *fd : {&listenFd_, &wakeFd_[0], &wakeFd_[1]})
    {
        if (*fd >= 0)
        {
            ::close(*fd);
            *fd = -1;
        }
    }
    if (!path_.empty())
    {
        ::unlink(path_.c_str());
        path_.clear();
    }
}

void CommandServer::serve()
{
    for (;;)
    {
        pollfd fds[2] = {{listenFd_, POLLIN, 0}, {wakeFd_[0], POLLIN, 0}};
        if (::poll(fds, 2, -1) < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return;
        }
        if (fds[1].revents != 0)
        {
            return;
        }
        if ((fds[0].revents & POLLIN) != 0)
        {
#if defined(SOCK_CLOEXEC)
            const int32_t client = ::accept4(listenFd_, nullptr, nullptr, SOCK_CLOEXEC);
#else
            const int32_t client = ::accept(listenFd_, nullptr, nullptr);
            closeOnExec(client);
            const int32_t on = 1;
            ::setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
            if (client >= 0)
            {
                answer(client);
                ::close(client);
            }
        }
    }
}

void CommandServer::answer(int32_t client)
{
#if defined(SO_PEERCRED)
    ucred peer{};
    socklen_t size = sizeof peer;
    const bool known = ::getsockopt(client, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0;
    const uid_t peerUid = peer.uid;
#else
    // BSD and Darwin: the same answer through getpeereid.
    uid_t peerUid = 0;
    gid_t peerGid = 0;
    const bool known = ::getpeereid(client, &peerUid, &peerGid) == 0;
#endif
    if (!known || peerUid != expectedUid_)
    {
        return; // another user: closed, unanswered
    }
    const std::string line = readLine(client, 1000);
    const auto parsed = parseCommandLine(line);
    std::string reply;
    if (!parsed)
    {
        reply = "error malformed";
    }
    else if (!isKnownCommand(parsed->command))
    {
        reply = "error unknown-command";
    }
    else
    {
        reply = handler_ ? handler_(*parsed) : std::string("ok");
    }
    writeAll(client, reply + "\n");
}

std::string sendCommand(const std::filesystem::path &socketPath, std::string line, int32_t timeoutMs)
{
    sockaddr_un address{};
    if (!fillAddress(socketPath, address))
    {
        return {};
    }
    const int32_t fd = streamSocket();
    if (fd < 0)
    {
        return {};
    }
    std::string reply;
    if (::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0)
    {
        if (line.empty() || line.back() != '\n')
        {
            line += '\n';
        }
        writeAll(fd, line);
        reply = readLine(fd, timeoutMs);
        if (!reply.empty() && reply.back() == '\n')
        {
            reply.pop_back();
        }
        else
        {
            reply.clear(); // no complete answer
        }
    }
    ::close(fd);
    return reply;
}

} // namespace Posix

// ── Instance: the application's one lock and one channel ─────────────

namespace Instance
{

namespace
{
Posix::InstanceLock g_lock;
Posix::CommandServer g_server;
std::filesystem::path g_dir;
int32_t g_waitedMs = 0;

std::filesystem::path dirFor(const std::string &appId)
{
    return Posix::instanceDir(appId, Posix::environment, ::getuid());
}
} // namespace

bool acquire(const std::string &appId, int32_t waitForPredecessorMs)
{
    g_dir = dirFor(appId);
    g_waitedMs = 0;
    // A restart finds its predecessor still exiting: look again every 100 ms.
    while (!g_lock.tryAcquire(g_dir / "lock"))
    {
        if (g_waitedMs >= waitForPredecessorMs)
        {
            return false;
        }
        ::usleep(100 * 1000);
        g_waitedMs += 100;
    }
    return true;
}

int32_t waitedMs()
{
    return g_waitedMs;
}

std::string send(const std::string &appId, const std::string &command, int32_t timeoutMs)
{
    return Posix::sendCommand(dirFor(appId) / "cmd", command, timeoutMs);
}

void listen()
{
    if (!g_lock.held())
    {
        return; // only the running copy listens
    }
    g_server.start(g_dir / "cmd", ::getuid(),
                   [](const ParsedCommand &command)
                   {
                       if (command.command != "ping")
                       {
                           post(InstanceCommand{command.command, command.args});
                       }
                       return std::string("ok");
                   });
}

void release()
{
    g_server.stop();
    g_lock.release();
}

} // namespace Instance

ServiceChoice Posix::instanceChoice()
{
    // Where the lock is, once taken: the first thing to look at when a
    // second start says "already running".
    return {"Instance", "flock+unix-socket", ServiceState::Ready,
            Instance::g_lock.held() ? Instance::g_dir.string() : std::string()};
}

} // namespace Kaiwa::Platform
