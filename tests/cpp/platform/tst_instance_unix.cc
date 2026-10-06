/**
 * @file tst_instance_unix.cc
 * @brief One running copy per login on Linux and macOS, and the command
 * channel (spec 026 T029, contracts/command-channel.md; macOS since spec 028
 * T010).
 *
 * Each test works in its own temporary runtime folder; exclusivity is
 * checked across two processes, since that is what a second start is.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "posix/instance_unix.hh"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <climits>
#endif

using namespace Kaiwa::Platform;
using namespace Kaiwa::Platform::Posix;
namespace fs = std::filesystem;

namespace
{
std::function<const char *(const char *)> env(std::map<std::string, std::string> values)
{
    auto shared = std::make_shared<std::map<std::string, std::string>>(std::move(values));
    return [shared](const char *name) -> const char *
    {
        const auto found = shared->find(name);
        return found == shared->end() ? nullptr : found->second.c_str();
    };
}

class InstanceUnix : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        char pattern[] = "/tmp/kaiwa-instance-XXXXXX";
        ASSERT_NE(::mkdtemp(pattern), nullptr);
        runtime_ = pattern;
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(runtime_, ec);
    }
    fs::path dirFor(const std::string &session) const
    {
        return instanceDir("KaiwaLens", env({{"XDG_RUNTIME_DIR", runtime_.string()}, {"XDG_SESSION_ID", session}}),
                           ::getuid());
    }
    fs::path runtime_;
};
} // namespace

TEST_F(InstanceUnix, TheFolderIsPerAppAndPerLogin)
{
    EXPECT_EQ(dirFor("3"), runtime_ / "KaiwaLens" / "3");
    EXPECT_EQ(instanceDir("KaiwaLens", env({{"XDG_RUNTIME_DIR", "/run/user/1000"}}), 1000),
              fs::path("/run/user/1000/KaiwaLens/default"));
#if defined(__APPLE__)
    // No runtime folder on macOS: the per-user temporary folder, which only
    // this user can enter (spec 028 R13).
    char temp[PATH_MAX];
    ASSERT_GT(::confstr(_CS_DARWIN_USER_TEMP_DIR, temp, sizeof temp), 0U);
    EXPECT_EQ(instanceDir("KotobaBattle", env({{"XDG_SESSION_ID", "c2"}}), 1000),
              fs::path(temp) / "KotobaBattle-runtime" / "c2");
    // Never inside kaiwa_core's scratch root, <temp>/<appId>, whose sweep
    // removes what is not named for a running process.
    EXPECT_NE(instanceDir("KaiwaLens", env({}), 1000).parent_path(), fs::path(temp) / "KaiwaLens");
#else
    // No runtime folder: /tmp, with the uid so users do not collide.
    EXPECT_EQ(instanceDir("KotobaBattle", env({{"XDG_SESSION_ID", "c2"}}), 1000),
              fs::path("/tmp/KotobaBattle-1000/c2"));
#endif
    // A session id cannot climb out of its folder.
    EXPECT_EQ(instanceDir("KaiwaLens", env({{"XDG_RUNTIME_DIR", "/run/user/1"}, {"XDG_SESSION_ID", "../x"}}), 1),
              fs::path("/run/user/1/KaiwaLens/default"));
}

TEST_F(InstanceUnix, ASecondProcessCannotTakeTheLock)
{
    InstanceLock first;
    ASSERT_TRUE(first.tryAcquire(dirFor("1") / "lock")) << first.lastError();
    EXPECT_EQ(fs::status(dirFor("1")).permissions() & fs::perms::all, fs::perms::owner_all);

    const auto childTries = [this]
    {
        const pid_t pid = ::fork();
        if (pid == 0)
        {
            InstanceLock second;
            ::_exit(second.tryAcquire(dirFor("1") / "lock") ? 0 : 1);
        }
        int32_t status = 0;
        ::waitpid(pid, &status, 0);
        return WIFEXITED(status) && WEXITSTATUS(status) == 0;
    };
    EXPECT_FALSE(childTries()) << "the lock was taken twice";

    // Released - as the kernel does when the holder dies - it is free again.
    first.release();
    EXPECT_TRUE(childTries());
}

TEST_F(InstanceUnix, TwoLoginsHoldTwoLocks)
{
    InstanceLock one;
    InstanceLock two;
    EXPECT_TRUE(one.tryAcquire(dirFor("1") / "lock"));
    EXPECT_TRUE(two.tryAcquire(dirFor("2") / "lock"));
}

TEST_F(InstanceUnix, PingRoundTrip)
{
    std::mutex mutex;
    std::vector<ParsedCommand> received;
    CommandServer server;
    ASSERT_TRUE(server.start(dirFor("1") / "cmd", ::getuid(),
                             [&](const ParsedCommand &command)
                             {
                                 std::lock_guard lock(mutex);
                                 received.push_back(command);
                                 return std::string("ok");
                             }))
        << server.lastError();
    EXPECT_EQ(fs::status(dirFor("1") / "cmd").permissions() & fs::perms::all,
              fs::perms::owner_read | fs::perms::owner_write);

    EXPECT_EQ(sendCommand(dirFor("1") / "cmd", "ping", 2000), "ok");
    EXPECT_EQ(sendCommand(dirFor("1") / "cmd", "capture now\n", 2000), "ok");
    EXPECT_EQ(sendCommand(dirFor("1") / "cmd", "format-disk", 2000), "error unknown-command");
    {
        std::lock_guard lock(mutex);
        ASSERT_EQ(received.size(), 2u);
        EXPECT_EQ(received[1].command, "capture");
        ASSERT_EQ(received[1].args.size(), 1u);
        EXPECT_EQ(received[1].args[0], "now");
    }

    server.stop();
    EXPECT_FALSE(fs::exists(dirFor("1") / "cmd"));
    // Nothing listening: no reply, not a hang.
    EXPECT_EQ(sendCommand(dirFor("1") / "cmd", "ping", 500), "");
}

TEST_F(InstanceUnix, AnotherUserIsNotAnswered)
{
    // SO_PEERCRED can only report our own uid here, so the server expects
    // someone else's: the connection must close unanswered and nothing run.
    std::atomic<int32_t> handled{0};
    CommandServer server;
    ASSERT_TRUE(server.start(dirFor("1") / "cmd", ::getuid() + 1,
                             [&](const ParsedCommand &)
                             {
                                 ++handled;
                                 return std::string("ok");
                             }));
    EXPECT_EQ(sendCommand(dirFor("1") / "cmd", "quit", 1000), "");
    EXPECT_EQ(handled.load(), 0);
}
