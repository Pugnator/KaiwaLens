/// @file instance_unix.hpp
/// @brief The single-instance lock and the command channel on Linux, as
/// pieces the tests can hold two of (spec 026 T029,
/// contracts/command-channel.md). Instance:: in instance_unix.cc is the
/// application's one of each.
#pragma once

#include "kaiwa/platform/instance.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <thread>

namespace Kaiwa::Platform::Linux
{

/// Where one login's copy keeps its lock and socket:
/// $XDG_RUNTIME_DIR/<appId>/<session>, or /tmp/<appId>-<uid>/<session>
/// without a runtime directory. <session> is $XDG_SESSION_ID ("default"
/// when unset), so two logins of one user each run their own copy, as on
/// Windows.
std::filesystem::path instanceDir(const std::string &appId, const std::function<const char *(const char *)> &getenv,
                                  unsigned uid);

/// flock(LOCK_EX | LOCK_NB) on a file, held while this object lives. The
/// kernel drops it when the process ends, crash included, so a stale lock
/// can never block a restart. Not inherited by programs this one starts.
class InstanceLock
{
  public:
    InstanceLock() = default;
    ~InstanceLock();
    InstanceLock(const InstanceLock &) = delete;
    InstanceLock &operator=(const InstanceLock &) = delete;

    /// Create @p lockFile's directory (mode 0700) and take the lock; false
    /// when another holder has it, or the file cannot be made (lastError()).
    bool tryAcquire(const std::filesystem::path &lockFile);
    bool held() const
    {
        return fd_ >= 0;
    }
    void release();
    std::string lastError() const
    {
        return error_;
    }

  private:
    int fd_ = -1;
    std::string error_;
};

/// The channel's listening end: an AF_UNIX stream socket, one line per
/// connection, answered with one line, then closed. Connections from any
/// uid but @p expectedUid are closed unanswered (SO_PEERCRED).
class CommandServer
{
  public:
    /// The reply for an accepted, known command ("ok", or "error <why>").
    using Handler = std::function<std::string(const ParsedCommand &)>;

    CommandServer() = default;
    ~CommandServer();
    CommandServer(const CommandServer &) = delete;
    CommandServer &operator=(const CommandServer &) = delete;

    /// Replace whatever is at @p socketPath and listen there, on a thread.
    bool start(const std::filesystem::path &socketPath, unsigned expectedUid, Handler handler);
    /// Stop listening and remove the socket.
    void stop();
    std::string lastError() const
    {
        return error_;
    }

  private:
    void serve();
    void answer(int client);

    int listenFd_ = -1;
    int wakeFd_[2] = {-1, -1};
    unsigned expectedUid_ = 0;
    Handler handler_;
    std::filesystem::path path_;
    std::thread thread_;
    std::string error_;
};

/// Send @p line (a newline is added when missing) to the server at
/// @p socketPath; its one-line reply without the newline, or "" when
/// nothing listens there or it did not answer within @p timeoutMs.
std::string sendCommand(const std::filesystem::path &socketPath, std::string line, int timeoutMs);

} // namespace Kaiwa::Platform::Linux
