/**
 * @file tst_logind.cc
 * @brief The session lock through logind (spec 026 T085, spec 032 T019),
 *        against a fake logind on a private bus.
 *
 * Runs only on the private bus dbus-run-session gives (KAIWA_PRIVATE_BUS=1);
 * the fake takes logind's name there and sends what logind sends when the
 * screen locks: a LockedHint change, or the session's Lock and Unlock.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/events.hh"
#include "linux/dbus.hh"
#include "linux/session_lock_logind.hh"

#include <chrono>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <variant>

using namespace Kaiwa::Platform;

namespace
{
constexpr const char *kSession = "/org/freedesktop/login1/session/_31";

bool privateBus()
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    const char *flag = std::getenv("KAIWA_PRIVATE_BUS");
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    return flag != nullptr && std::string(flag) == "1" && std::getenv("DBUS_SESSION_BUS_ADDRESS") != nullptr;
}

/// logind's name on the private bus, and the signals it sends.
class FakeLogind
{
  public:
    FakeLogind()
    {
        bus_ = DBus::Connection::open(DBUS_BUS_SESSION);
        ok_ = bus_ != nullptr && bus_->requestName(Logind::kBusName);
    }
    ~FakeLogind()
    {
        if (ok_)
        {
            bus_->releaseName(Logind::kBusName);
        }
    }
    bool ok() const
    {
        return ok_;
    }
    void lockedHint(bool locked)
    {
        DBus::Message m = DBus::Message::signal(kSession, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        DBus::Writer w(m.get());
        w.str(Logind::kSessionInterface);
        w.array("{sv}",
                [&](DBus::Writer &a) { a.entry("LockedHint", "b", [&](DBus::Writer &v) { v.boolean(locked); }); });
        w.array("s", [](DBus::Writer &) {});
        send(m);
    }
    void sessionSignal(const char *member)
    {
        send(DBus::Message::signal(kSession, Logind::kSessionInterface, member));
    }

  private:
    void send(const DBus::Message &m)
    {
        bus_->send(m);
        dbus_connection_flush(bus_->raw());
    }
    std::unique_ptr<DBus::Connection> bus_;
    bool ok_ = false;
};

void drain()
{
    Event event;
    while (nextEvent(event))
    {
    }
}

/// Dispatch the watching connection until an event of type T, or @p ms.
template <typename T> bool arrives(DBus::Connection &bus, int32_t ms)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < deadline)
    {
        bus.dispatch();
        Event event;
        while (nextEvent(event))
        {
            if (std::holds_alternative<T>(event))
            {
                return true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

class LogindLock : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        if (!privateBus())
        {
            GTEST_SKIP() << "only on a private bus: run under dbus-run-session with KAIWA_PRIVATE_BUS=1";
        }
        bus = DBus::Connection::session();
        ASSERT_NE(bus, nullptr);
        Logind::resetForTests();
        drain();
    }
    void TearDown() override
    {
        Logind::resetForTests();
    }
    DBus::Connection *bus = nullptr;
};
} // namespace

TEST_F(LogindLock, TheLockedHintPostsLockedThenUnlocked)
{
    FakeLogind logind;
    if (!logind.ok())
    {
        GTEST_SKIP() << "another logind owns " << Logind::kBusName << " on this bus";
    }
    Logind::watchOn(*bus, kSession);
    logind.lockedHint(true);
    EXPECT_TRUE(arrives<SessionLocked>(*bus, 2000));
    logind.lockedHint(false);
    EXPECT_TRUE(arrives<SessionUnlocked>(*bus, 2000));
}

TEST_F(LogindLock, LockAndTheHintTogetherAreOneLock)
{
    FakeLogind logind;
    if (!logind.ok())
    {
        GTEST_SKIP() << "another logind owns " << Logind::kBusName << " on this bus";
    }
    Logind::watchOn(*bus, kSession);
    // A desktop that sends both: the first is the lock, the second nothing.
    logind.sessionSignal("Lock");
    EXPECT_TRUE(arrives<SessionLocked>(*bus, 2000));
    logind.lockedHint(true);
    EXPECT_FALSE(arrives<SessionLocked>(*bus, 300)) << "one lock was posted twice";
    logind.sessionSignal("Unlock");
    EXPECT_TRUE(arrives<SessionUnlocked>(*bus, 2000));
}
