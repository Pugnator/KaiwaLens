/// @file child_posix.cc
/// @brief A child with pipes on Linux and macOS (spec 065): posix_spawn with
/// the pipes' ends dup'ed onto its standard input and output.

#include "kaiwa/platform/child.hh"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char **environ;

namespace Kaiwa::Platform
{

namespace
{
std::string g_lastError;

void closeFd(int &fd)
{
    if (fd >= 0)
    {
        ::close(fd);
        fd = -1;
    }
}
} // namespace

struct Child::Impl
{
    pid_t pid = -1;
    int in = -1;  ///< our end of the child's standard input
    int out = -1; ///< our end of the child's standard output
    std::string pending;
    bool reaped = false;
    int status = 0;
};

Child::Child(std::unique_ptr<Impl> impl) : impl_(std::move(impl))
{
}

std::unique_ptr<Child> Child::start(const std::string &path, const std::vector<std::string> &args)
{
    // Writing to a program that has gone must be an error, not a signal.
    std::signal(SIGPIPE, SIG_IGN);

    int toChild[2] = {-1, -1};
    int fromChild[2] = {-1, -1};
    if (::pipe(toChild) != 0 || ::pipe(fromChild) != 0)
    {
        g_lastError = std::strerror(errno);
        for (int fd : {toChild[0], toChild[1], fromChild[0], fromChild[1]})
        {
            if (fd >= 0)
            {
                ::close(fd);
            }
        }
        return nullptr;
    }
    // Ours must not leak into a later child.
    for (int fd : {toChild[1], fromChild[0]})
    {
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    }

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, toChild[0], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, fromChild[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, toChild[0]);
    posix_spawn_file_actions_addclose(&actions, fromChild[1]);

    std::vector<char *> argv;
    argv.push_back(const_cast<char *>(path.c_str()));
    for (const auto &arg : args)
    {
        argv.push_back(const_cast<char *>(arg.c_str()));
    }
    argv.push_back(nullptr);

    pid_t pid = 0;
    const int error = ::posix_spawn(&pid, path.c_str(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    ::close(toChild[0]);
    ::close(fromChild[1]);
    if (error != 0)
    {
        g_lastError = std::strerror(error);
        ::close(toChild[1]);
        ::close(fromChild[0]);
        return nullptr;
    }
    auto impl = std::make_unique<Impl>();
    impl->pid = pid;
    impl->in = toChild[1];
    impl->out = fromChild[0];
    return std::unique_ptr<Child>(new Child(std::move(impl)));
}

std::string Child::lastError()
{
    return g_lastError;
}

Child::~Child()
{
    closeInput();
    closeFd(impl_->out);
    if (impl_->reaped)
    {
        return;
    }
    // A second to leave on its own (its input has ended), then the signal.
    for (int i = 0; i < 20; ++i)
    {
        if (::waitpid(impl_->pid, &impl_->status, WNOHANG) == impl_->pid)
        {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    ::kill(impl_->pid, SIGKILL);
    ::waitpid(impl_->pid, &impl_->status, 0);
}

bool Child::write(const void *data, std::size_t size)
{
    const char *bytes = static_cast<const char *>(data);
    while (size > 0)
    {
        if (impl_->in < 0)
        {
            return false;
        }
        const ssize_t wrote = ::write(impl_->in, bytes, size);
        if (wrote < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return false;
        }
        bytes += wrote;
        size -= static_cast<std::size_t>(wrote);
    }
    return true;
}

void Child::closeInput()
{
    closeFd(impl_->in);
}

bool Child::readLine(std::string &line)
{
    while (true)
    {
        const auto newline = impl_->pending.find('\n');
        if (newline != std::string::npos)
        {
            line = impl_->pending.substr(0, newline);
            impl_->pending.erase(0, newline + 1);
            return true;
        }
        if (impl_->out < 0)
        {
            return false;
        }
        char block[4096];
        const ssize_t got = ::read(impl_->out, block, sizeof(block));
        if (got < 0 && errno == EINTR)
        {
            continue;
        }
        if (got <= 0)
        {
            closeFd(impl_->out);
            if (!impl_->pending.empty())
            {
                line.swap(impl_->pending);
                impl_->pending.clear();
                return true;
            }
            return false;
        }
        impl_->pending.append(block, static_cast<std::size_t>(got));
    }
}

int Child::wait()
{
    if (!impl_->reaped)
    {
        ::waitpid(impl_->pid, &impl_->status, 0);
        impl_->reaped = true;
    }
    return WIFEXITED(impl_->status) ? WEXITSTATUS(impl_->status) : -1;
}

} // namespace Kaiwa::Platform
