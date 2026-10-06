/**
 * @file tst_portals.cc
 * @brief The portal clients against a fake xdg-desktop-portal (spec 026
 * T068, T069). Runs only on a private bus - `dbus-run-session`, with
 * KAIWA_PRIVATE_BUS=1 - never on a learner's session bus, where the real
 * portal would put a dialog up.
 *
 * The fake owns org.freedesktop.portal.Desktop, answers the ScreenCast,
 * GlobalShortcuts and Registry calls as the real one does - a Request
 * path at once, the Response signal after - and records what it was
 * asked. PipeWire itself is not here: the descriptor the fake hands over
 * is one end of a pipe, and the test only checks it arrived.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/session.hh"
#include "kaiwa/platform/events.hh"
#include "kaiwa/platform/hotkeys.hh"
#include "linux/dbus.hh"
#include "linux/portal.hh"
#include "linux/portal_globalshortcuts.hh"
#include "linux/portal_screencast.hh"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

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

/// a{sv} as strings: numbers and booleans printed.
std::map<std::string, std::string> readOptions(DBus::Reader options)
{
    std::map<std::string, std::string> out;
    while (!options.atEnd())
    {
        DBus::Reader entry = options.recurse();
        const std::string key = entry.str();
        DBus::Reader value = entry.recurse();
        switch (value.type())
        {
        case DBUS_TYPE_STRING:
        case DBUS_TYPE_OBJECT_PATH:
            out[key] = value.str();
            break;
        case DBUS_TYPE_UINT32:
            out[key] = std::to_string(value.u32());
            break;
        case DBUS_TYPE_BOOLEAN:
            out[key] = value.boolean() ? "true" : "false";
            break;
        default:
            out[key] = "?";
            break;
        }
    }
    return out;
}

/// The Request path the real portal would answer @p call's @p token on.
std::string requestPathFor(DBusMessage *call, const std::string &token)
{
    std::string path = "/org/freedesktop/portal/desktop/request/";
    for (const char *sender = dbus_message_get_sender(call); *sender != '\0'; ++sender)
    {
        if (*sender == ':')
        {
            continue;
        }
        path += *sender == '.' ? '_' : *sender;
    }
    return path + "/" + token;
}

class FakePortal
{
  public:
    FakePortal()
    {
        bus_ = DBus::Connection::open(DBUS_BUS_SESSION);
        if (bus_ == nullptr || !bus_->requestName(Portal::kBusName))
        {
            return;
        }
        bus_->exportObject(Portal::kObjectPath, [this](DBusMessage *call) { return onCall(call); });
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
    ~FakePortal()
    {
        running_ = false;
        if (thread_.joinable())
        {
            thread_.join();
        }
        if (bus_ != nullptr)
        {
            bus_->releaseName(Portal::kBusName);
        }
    }
    bool ok() const
    {
        return running_.load();
    }
    void refuseStart()
    {
        startCode_ = 1;
    }
    std::map<std::string, std::string> selectOptions()
    {
        std::lock_guard lock(mutex_);
        return selectOptions_;
    }
    std::vector<std::pair<std::string, std::string>> boundShortcuts()
    {
        std::lock_guard lock(mutex_);
        return shortcuts_;
    }
    bool registered()
    {
        std::lock_guard lock(mutex_);
        return registered_;
    }
    int32_t closed()
    {
        std::lock_guard lock(mutex_);
        return closed_;
    }
    /// The desktop reports a press of @p shortcut in @p session.
    void activate(const std::string &session, const std::string &shortcut)
    {
        DBus::Message signal =
            DBus::Message::signal(Portal::kObjectPath, "org.freedesktop.portal.GlobalShortcuts", "Activated");
        DBus::Writer w(signal.get());
        w.objectPath(session).str(shortcut);
        dbus_uint64_t stamp = 12345;
        DBusMessageIter iter;
        dbus_message_iter_init_append(signal.get(), &iter);
        // The Writer appended two values already; continue after them.
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_UINT64, &stamp);
        DBus::Writer(&iter).array("{sv}", [](DBus::Writer &) {});
        bus_->send(signal);
    }

  private:
    void respond(DBusMessage *call, const std::string &token, std::uint32_t code,
                 const std::function<void(DBus::Writer &)> &results)
    {
        const std::string path = requestPathFor(call, token);
        DBus::Message reply = DBus::Message::methodReturn(call);
        DBus::Writer(reply.get()).objectPath(path);
        bus_->send(reply);
        DBus::Message signal = DBus::Message::signal(path.c_str(), "org.freedesktop.portal.Request", "Response");
        DBus::Writer w(signal.get());
        w.u32(code);
        w.array("{sv}", results);
        bus_->send(signal);
    }

    std::string newSession(DBusMessage *call, const std::string &token)
    {
        std::string path = requestPathFor(call, token);
        path.replace(path.find("/request/"), 9, "/session/");
        bus_->exportObject(path,
                           [this](DBusMessage *close)
                           {
                               if (std::string(dbus_message_get_member(close)) == "Close")
                               {
                                   std::lock_guard lock(mutex_);
                                   ++closed_;
                               }
                               bus_->send(DBus::Message::methodReturn(close));
                               return true;
                           });
        return path;
    }

    bool onCall(DBusMessage *call)
    {
        const char *interfaceName = dbus_message_get_interface(call);
        const char *memberName = dbus_message_get_member(call);
        const std::string interface = interfaceName != nullptr ? interfaceName : "";
        const std::string member = memberName != nullptr ? memberName : "";
        DBus::Reader args(call);
        if (interface == "org.freedesktop.host.portal.Registry" && member == "Register")
        {
            std::lock_guard lock(mutex_);
            registered_ = args.str() == "KaiwaPortalTests";
            bus_->send(DBus::Message::methodReturn(call));
            return true;
        }
        if (member == "CreateSession")
        {
            const auto options = readOptions(args.recurse());
            const std::string session = newSession(call, options.at("session_handle_token"));
            respond(call, options.at("handle_token"), 0,
                    [&](DBus::Writer &r) { r.entry("session_handle", "s", [&](DBus::Writer &v) { v.str(session); }); });
            return true;
        }
        if (interface == "org.freedesktop.portal.ScreenCast" && member == "SelectSources")
        {
            args.str(); // the session
            const auto options = readOptions(args.recurse());
            {
                std::lock_guard lock(mutex_);
                selectOptions_ = options;
            }
            respond(call, options.at("handle_token"), 0, [](DBus::Writer &) {});
            return true;
        }
        if (interface == "org.freedesktop.portal.ScreenCast" && member == "Start")
        {
            args.str(); // the session
            args.str(); // the parent window
            const auto options = readOptions(args.recurse());
            const std::uint32_t code = startCode_.load();
            respond(
                call, options.at("handle_token"), code,
                [code](DBus::Writer &r)
                {
                    if (code != 0)
                    {
                        return;
                    }
                    r.entry("restore_token", "s", [](DBus::Writer &v) { v.str("tok-1"); });
                    r.entry(
                        "streams", "a(ua{sv})",
                        [](DBus::Writer &v)
                        {
                            auto stream =
                                [](DBus::Writer &list, std::uint32_t node, int32_t x, int32_t y, int32_t w, int32_t h)
                            {
                                list.structure(
                                    [&](DBus::Writer &s)
                                    {
                                        s.u32(node);
                                        s.array(
                                            "{sv}",
                                            [&](DBus::Writer &p)
                                            {
                                                p.entry("position", "(ii)", [&](DBus::Writer &pv)
                                                        { pv.structure([&](DBus::Writer &st) { st.i32(x).i32(y); }); });
                                                p.entry("size", "(ii)", [&](DBus::Writer &pv)
                                                        { pv.structure([&](DBus::Writer &st) { st.i32(w).i32(h); }); });
                                                p.entry("source_type", "u", [](DBus::Writer &pv) { pv.u32(1); });
                                            });
                                    });
                            };
                            v.array("(ua{sv})",
                                    [&](DBus::Writer &list)
                                    {
                                        stream(list, 42, 0, 0, 1920, 1080);
                                        stream(list, 43, 1920, 0, 1280, 1024);
                                    });
                        });
                });
            return true;
        }
        if (interface == "org.freedesktop.portal.ScreenCast" && member == "OpenPipeWireRemote")
        {
            int32_t ends[2] = {-1, -1};
            if (::pipe(ends) != 0)
            {
                bus_->send(DBus::Message::error(call, "org.freedesktop.portal.Error.Failed", "no pipe"));
                return true;
            }
            DBus::Message reply = DBus::Message::methodReturn(call);
            DBusMessageIter iter;
            dbus_message_iter_init_append(reply.get(), &iter);
            dbus_message_iter_append_basic(&iter, DBUS_TYPE_UNIX_FD, &ends[0]);
            bus_->send(reply);
            ::close(ends[0]); // libdbus dup'd it
            ::close(ends[1]);
            return true;
        }
        if (interface == "org.freedesktop.portal.GlobalShortcuts" && member == "BindShortcuts")
        {
            args.str(); // the session
            std::vector<std::pair<std::string, std::string>> bound;
            DBus::Reader list = args.recurse();
            while (!list.atEnd())
            {
                DBus::Reader shortcut = list.recurse();
                const std::string id = shortcut.str();
                const auto props = readOptions(shortcut.recurse());
                const auto trigger = props.find("preferred_trigger");
                bound.emplace_back(id, trigger != props.end() ? trigger->second : "");
            }
            args.str(); // the parent window
            const auto options = readOptions(args.recurse());
            {
                std::lock_guard lock(mutex_);
                shortcuts_ = bound;
            }
            respond(call, options.at("handle_token"), 0, [](DBus::Writer &) {});
            return true;
        }
        bus_->send(DBus::Message::error(call, "org.freedesktop.DBus.Error.UnknownMethod", member));
        return true;
    }

    std::unique_ptr<DBus::Connection> bus_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<std::uint32_t> startCode_{0};
    std::mutex mutex_;
    std::map<std::string, std::string> selectOptions_;
    std::vector<std::pair<std::string, std::string>> shortcuts_;
    bool registered_ = false;
    int32_t closed_ = 0;
};

class Portals : public ::testing::Test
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
        clearEvents();
    }
    /// Pump the client's bus until @p done or @p ms pass.
    static bool pumpUntil(DBus::Connection &connection, int32_t ms, const std::function<bool()> &done)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < deadline)
        {
            connection.dispatch();
            if (done())
            {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return done();
    }

    DBus::Connection *bus = nullptr;
};
} // namespace

TEST(PortalRules, TheRequestPathIsTheSenderWithTheToken)
{
    if (!privateBus())
    {
        GTEST_SKIP() << "only on a private bus";
    }
    DBus::Connection *bus = DBus::Connection::session();
    ASSERT_NE(bus, nullptr);
    const std::string name = bus->uniqueName(); // ":1.42"
    std::string expected = "/org/freedesktop/portal/desktop/request/";
    for (const char c : name.substr(1))
    {
        expected += c == '.' ? '_' : c;
    }
    EXPECT_EQ(Portal::requestPath(*bus, "tok"), expected + "/tok");
    EXPECT_NE(Portal::newToken(), Portal::newToken());
}

// Spec 032 T021: after a refusal the dialog is not shown again by itself -
// a Watch tick would otherwise ask every 400 ms - only after the learner
// acts again (ScreenCapture::askPermission on their next capture).
TEST(PortalRules, ARefusalIsNotAskedAgainUntilTheLearnerAsks)
{
    PortalCapture::AskLatch ask;
    EXPECT_TRUE(ask.mayAsk());
    ask.refused();
    EXPECT_FALSE(ask.mayAsk());
    EXPECT_FALSE(ask.mayAsk()) << "asking twice does not lift it";
    ask.learnerAsked();
    EXPECT_TRUE(ask.mayAsk());
}

TEST(PortalRules, StreamForPicksTheScreenWithMostOfTheSelection)
{
    const std::vector<Portal::Stream> streams = {{42, 0, 0, 1920, 1080, 1}, {43, 1920, 0, 1280, 1024, 1}};
    EXPECT_EQ(PortalCapture::streamFor(streams, {100, 100, 200, 200}), 0);
    EXPECT_EQ(PortalCapture::streamFor(streams, {1900, 100, 100, 100}), 1); // 20 px left, 80 right
    EXPECT_EQ(PortalCapture::streamFor(streams, {5000, 100, 100, 100}), -1);
    // A stream without geometry stands for the whole desktop.
    EXPECT_EQ(PortalCapture::streamFor({{7, 0, 0, 0, 0, 1}}, {5000, 100, 100, 100}), 0);
}

TEST_F(Portals, TheApplicationRegistersWithThePortal)
{
    FakePortal portal;
    if (!portal.ok())
    {
        // A real xdg-desktop-portal was activated on this bus (a desktop's
        // machine): the fake cannot take its name, and this bus is not
        // the private one the test needs.
        GTEST_SKIP() << "another portal owns " << Portal::kBusName << " on this bus";
    }
    std::string reason;
    EXPECT_TRUE(Portal::registerApp(*bus, "KaiwaPortalTests", reason)) << reason;
    EXPECT_TRUE(portal.registered());
}

TEST_F(Portals, AScreenCastSessionGivesStreamsATokenAndADescriptor)
{
    FakePortal portal;
    if (!portal.ok())
    {
        // A real xdg-desktop-portal was activated on this bus (a desktop's
        // machine): the fake cannot take its name, and this bus is not
        // the private one the test needs.
        GTEST_SKIP() << "another portal owns " << Portal::kBusName << " on this bus";
    }
    PortalCapture::Session session;
    ServiceState state = ServiceState::Unavailable;
    std::string error;
    ASSERT_TRUE(PortalCapture::startSession(*bus, 5, "old-token", 10000, session, state, error)) << error;
    EXPECT_EQ(state, ServiceState::Ready);
    ASSERT_EQ(session.streams.size(), 2u);
    EXPECT_EQ(session.streams[0].nodeId, 42u);
    EXPECT_EQ(session.streams[0].width, 1920);
    EXPECT_EQ(session.streams[1].nodeId, 43u);
    EXPECT_EQ(session.streams[1].x, 1920);
    EXPECT_EQ(session.streams[1].height, 1024);
    EXPECT_EQ(session.restoreToken, "tok-1");
    EXPECT_GE(session.pipewireFd, 0);
    if (session.pipewireFd >= 0)
    {
        ::close(session.pipewireFd);
    }
    // Monitors, all of them, the cursor drawn, remembered, from last time.
    const auto asked = portal.selectOptions();
    EXPECT_EQ(asked.at("types"), "1");
    EXPECT_EQ(asked.at("multiple"), "true");
    EXPECT_EQ(asked.at("cursor_mode"), "1");
    EXPECT_EQ(asked.at("persist_mode"), "2");
    EXPECT_EQ(asked.at("restore_token"), "old-token");

    PortalCapture::closeSession(*bus, session.handle);
    EXPECT_TRUE(pumpUntil(*bus, 2000, [&] { return portal.closed() > 0; }));
}

TEST_F(Portals, ACancelledDialogIsARefusal)
{
    FakePortal portal;
    if (!portal.ok())
    {
        // A real xdg-desktop-portal was activated on this bus (a desktop's
        // machine): the fake cannot take its name, and this bus is not
        // the private one the test needs.
        GTEST_SKIP() << "another portal owns " << Portal::kBusName << " on this bus";
    }
    portal.refuseStart();
    PortalCapture::Session session;
    ServiceState state = ServiceState::Unavailable;
    std::string error;
    EXPECT_FALSE(PortalCapture::startSession(*bus, 5, "", 10000, session, state, error));
    EXPECT_EQ(state, ServiceState::Refused);
    EXPECT_NE(error.find("cancelled"), std::string::npos) << error;
    // The session was closed again.
    EXPECT_TRUE(pumpUntil(*bus, 2000, [&] { return portal.closed() > 0; }));
}

// Spec 032 T014: a refusal reaches the application as a code it can say in
// the learner's language, with the portal's own words kept for the log.
TEST_F(Portals, ARefusedShareCarriesItsCode)
{
    FakePortal portal;
    if (!portal.ok())
    {
        GTEST_SKIP() << "another portal owns " << Portal::kBusName << " on this bus";
    }
    portal.refuseStart();
    PortalCapture::Session session;
    ServiceState state = ServiceState::Unavailable;
    std::string error;
    EXPECT_FALSE(PortalCapture::startSession(*bus, 5, "", 10000, session, state, error));
    const auto [code, detail] = Refusal::splitReason(error);
    EXPECT_EQ(code, Refusal::ScreenDenied) << error;
    EXPECT_NE(detail.find("cancelled"), std::string_view::npos) << error;
    EXPECT_TRUE(pumpUntil(*bus, 2000, [&] { return portal.closed() > 0; }));
}

TEST_F(Portals, ShortcutsAreBoundAsASetAndAPressIsAnEvent)
{
    FakePortal portal;
    if (!portal.ok())
    {
        // A real xdg-desktop-portal was activated on this bus (a desktop's
        // machine): the fake cannot take its name, and this bus is not
        // the private one the test needs.
        GTEST_SKIP() << "another portal owns " << Portal::kBusName << " on this bus";
    }
    std::string handle;
    std::string error;
    ASSERT_TRUE(PortalShortcuts::createSession(*bus, handle, error)) << error;
    EXPECT_NE(handle.find("/session/"), std::string::npos) << handle;
    PortalShortcuts::watchActivated(*bus, handle);

    const auto capture = parseCombo("Ctrl+Alt+X");
    const auto menu = parseCombo("Shift+F5");
    ASSERT_TRUE(capture && menu);
    std::string request;
    ASSERT_TRUE(PortalShortcuts::requestBind(*bus, handle, {{7, *capture}, {9, *menu}}, request, error)) << error;
    const Portal::Response answer = Portal::waitResponse(*bus, request, 3000);
    ASSERT_TRUE(answer.arrived);
    EXPECT_EQ(answer.code, 0u);
    EXPECT_EQ(portal.boundShortcuts(),
              (std::vector<std::pair<std::string, std::string>>{{"kaiwa-7", "CTRL+ALT+x"}, {"kaiwa-9", "SHIFT+F5"}}));

    portal.activate(handle, "kaiwa-9");
    EXPECT_TRUE(pumpUntil(*bus, 2000, [] { return pendingEvents() > 0; }));
    Event event;
    ASSERT_TRUE(nextEvent(event));
    const auto *pressed = std::get_if<HotkeyPressed>(&event);
    ASSERT_NE(pressed, nullptr);
    EXPECT_EQ(pressed->id, 9);
    EXPECT_EQ(pressed->source, HotkeySource::Portal);

    // Another session's press is not ours.
    portal.activate("/org/freedesktop/portal/desktop/session/other/x", "kaiwa-7");
    EXPECT_FALSE(pumpUntil(*bus, 300, [] { return pendingEvents() > 0; }));
}
