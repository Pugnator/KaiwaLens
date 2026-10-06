/**
 * @file tst_sni_tray.cc
 * @brief The Linux tray against a fake StatusNotifierWatcher (spec 026
 * T056). Runs only on a private bus - `dbus-run-session`, with
 * KAIWA_PRIVATE_BUS=1 - never on a learner's session bus.
 *
 * The tray answers the desktop from Platform::pump(), as it does in the
 * application, so the test's own client calls asynchronously and pumps
 * while it waits.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/events.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/tray.hh"
#include "linux/dbus.hh"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <variant>

using namespace Kaiwa::Platform;

namespace
{
bool privateBus()
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    const char *flag = std::getenv("KAIWA_PRIVATE_BUS");
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    return flag != nullptr && std::string(flag) == "1" && std::getenv("DBUS_SESSION_BUS_ADDRESS") != nullptr;
}

/// A StatusNotifierWatcher of the test's own, on a thread: it records the
/// items that register.
class FakeWatcher
{
  public:
    FakeWatcher()
    {
        bus_ = DBus::Connection::open(DBUS_BUS_SESSION);
        if (bus_ == nullptr || !bus_->requestName("org.kde.StatusNotifierWatcher"))
        {
            return;
        }
        bus_->exportObject("/StatusNotifierWatcher",
                           [this](DBusMessage *call)
                           {
                               if (std::string(dbus_message_get_member(call)) == "RegisterStatusNotifierItem")
                               {
                                   DBus::Reader args(call);
                                   std::lock_guard lock(mutex_);
                                   registered_ = args.str();
                               }
                               bus_->send(DBus::Message::methodReturn(call));
                               return true;
                           });
        running_ = true;
        thread_ = std::thread(
            [this]
            {
                while (running_.load())
                {
                    dbus_connection_read_write_dispatch(bus_->raw(), 20);
                }
            });
    }
    ~FakeWatcher()
    {
        running_ = false;
        if (thread_.joinable())
        {
            thread_.join();
        }
        if (bus_ != nullptr)
        {
            bus_->releaseName("org.kde.StatusNotifierWatcher");
        }
    }
    bool ok() const
    {
        return running_.load();
    }
    std::string registered()
    {
        std::lock_guard lock(mutex_);
        return registered_;
    }

  private:
    std::unique_ptr<DBus::Connection> bus_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::mutex mutex_;
    std::string registered_;
};

/// Call @p request from @p client and pump the platform until it answers.
DBus::Message callWhilePumping(DBus::Connection &client, const DBus::Message &request)
{
    DBusPendingCall *pending = nullptr;
    dbus_connection_send_with_reply(client.raw(), request.get(), &pending, 3000);
    dbus_connection_flush(client.raw());
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (pending != nullptr && !dbus_pending_call_get_completed(pending) &&
           std::chrono::steady_clock::now() < deadline)
    {
        pump();
        // Dispatch, not only read: a pending call completes when its reply
        // is dispatched.
        dbus_connection_read_write_dispatch(client.raw(), 5);
    }
    DBusMessage *reply = pending != nullptr && dbus_pending_call_get_completed(pending)
                             ? dbus_pending_call_steal_reply(pending)
                             : nullptr;
    if (pending != nullptr)
    {
        dbus_pending_call_unref(pending);
    }
    return DBus::Message(reply);
}

TrayMenu sampleMenu()
{
    TrayMenu menu;
    menu.items.push_back({11, "Open", true});
    TrayItem separator;
    separator.separator = true;
    menu.items.push_back(separator);
    TrayItem more{20, "More"};
    more.submenu.push_back({21, "Inner"});
    menu.items.push_back(more);
    menu.items.push_back({12, "Quit"});
    return menu;
}

class SniTray : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        if (privateBus())
        {
            init({"KaiwaTrayTests", /*overlay=*/false});
        }
    }
    void SetUp() override
    {
        if (!privateBus())
        {
            GTEST_SKIP() << "only on a private bus: run under dbus-run-session with KAIWA_PRIVATE_BUS=1";
        }
        clearEvents();
    }
};
} // namespace

TEST_F(SniTray, WithoutATrayHostTheTrayIsUnavailable)
{
    EXPECT_FALSE(Tray::show("KaiwaLens", sampleMenu));
    EXPECT_EQ(Tray::state(), ServiceState::Unavailable);
}

TEST_F(SniTray, TheItemRegistersAndItsMenuIsTheModel)
{
    FakeWatcher watcher;
    ASSERT_TRUE(watcher.ok());
    ASSERT_TRUE(Tray::show("KaiwaLens 0.60", sampleMenu));
    EXPECT_EQ(Tray::state(), ServiceState::Ready);
    const std::string item = "org.kde.StatusNotifierItem-" + std::to_string(::getpid()) + "-1";
    EXPECT_EQ(watcher.registered(), item);

    auto client = DBus::Connection::open(DBUS_BUS_SESSION);
    ASSERT_NE(client, nullptr);

    // The menu, as a tray host reads it.
    DBus::Message request = DBus::Message::methodCall(item.c_str(), "/MenuBar", "com.canonical.dbusmenu", "GetLayout");
    DBus::Writer(request.get()).i32(0).i32(-1).strings({});
    const DBus::Message layout = callWhilePumping(*client, request);
    ASSERT_TRUE(layout) << "no answer to GetLayout";
    DBus::Reader args(layout.get());
    args.u32(); // revision
    DBus::Reader root = args.recurse();
    EXPECT_EQ(root.i32(), 0);
    root.skip(); // the root's properties
    DBus::Reader children = root.recurse();
    std::vector<std::string> labels;
    std::vector<std::int32_t> ids;
    while (!children.atEnd())
    {
        DBus::Reader child = children.recurse().recurse(); // variant, then struct
        ids.push_back(child.i32());
        DBus::Reader props = child.recurse();
        std::string label = "<separator>";
        while (!props.atEnd())
        {
            DBus::Reader entry = props.recurse();
            const std::string key = entry.str();
            DBus::Reader value = entry.recurse();
            if (key == "label")
            {
                label = value.str();
            }
        }
        labels.push_back(label);
    }
    EXPECT_EQ(labels, (std::vector<std::string>{"Open", "<separator>", "More", "Quit"}));

    // Choosing "Open" (the first node) posts the model's own id.
    DBus::Message event = DBus::Message::methodCall(item.c_str(), "/MenuBar", "com.canonical.dbusmenu", "Event");
    DBus::Writer w(event.get());
    w.i32(ids.at(0)).str("clicked");
    w.variant("i", [](DBus::Writer &v) { v.i32(0); });
    w.u32(0);
    ASSERT_TRUE(callWhilePumping(*client, event));
    Event posted;
    bool found = false;
    while (nextEvent(posted))
    {
        if (const auto *command = std::get_if<TrayCommand>(&posted))
        {
            EXPECT_EQ(command->item, 11);
            found = true;
        }
    }
    EXPECT_TRUE(found) << "no TrayCommand for the chosen item";

    // The icon is there, as ARGB pixmaps.
    DBus::Message get =
        DBus::Message::methodCall(item.c_str(), "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get");
    DBus::Writer(get.get()).str("org.kde.StatusNotifierItem").str("IconPixmap");
    const DBus::Message pixmaps = callWhilePumping(*client, get);
    ASSERT_TRUE(pixmaps);
    DBus::Reader pixmapArgs(pixmaps.get());
    DBus::Reader list = pixmapArgs.recurse().recurse(); // variant, then array
    int32_t count = 0;
    while (!list.atEnd())
    {
        DBus::Reader pixmap = list.recurse();
        const std::int32_t width = pixmap.i32();
        EXPECT_GT(width, 0);
        ++count;
    }
    EXPECT_GE(count, 1);

    Tray::remove();
    EXPECT_EQ(Tray::state(), ServiceState::Unavailable);
}
