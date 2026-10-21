/// @file session_lock_logind.cc
/// @brief Knowing when the session locks, on Linux, through logind (spec
/// 026 T085, research R11; spec 032 T019).
///
/// logind is the one interface every systemd desktop shares: the session's
/// LockedHint property changes when the screen locks, and its Lock and
/// Unlock signals are sent to the session. Both are watched, and a change
/// is posted once whichever arrives first. Without a system bus or a
/// logind session (a desktop without systemd) the service says so once and
/// KaiwaLens never pauses on its own.

#include "session_lock_logind.hh"

#include "kaiwa/platform/session_lock.hh"
#include "linux_internal.hh"

#include "logger/log.hpp"

#include <unistd.h>

#include <mutex>
#include <string>

namespace Kaiwa::Platform
{

namespace
{
std::mutex g_mutex;
std::string g_path; ///< the watched session's object path
bool g_locked = false;
ServiceState g_state = ServiceState::Unavailable;
std::string g_reason = "not watching";
DBus::Connection *g_bus = nullptr; ///< the system bus, when the application watches it

void report(bool locked)
{
    {
        std::lock_guard lock(g_mutex);
        if (locked == g_locked)
        {
            return;
        }
        g_locked = locked;
    }
    LOG_INFO("SessionLock: the session {}\n", locked ? "locked" : "unlocked");
    if (locked)
    {
        post(SessionLocked{});
    }
    else
    {
        post(SessionUnlocked{});
    }
}

/// PropertiesChanged(interface, changed a{sv}, invalidated as): LockedHint.
bool onPropertiesChanged(DBusMessage *message)
{
    DBus::Reader args(message);
    if (args.str() != Logind::kSessionInterface)
    {
        return false;
    }
    DBus::Reader changed = args.recurse();
    while (!changed.atEnd())
    {
        DBus::Reader entry = changed.recurse();
        const std::string name = entry.str();
        if (name == "LockedHint")
        {
            DBus::Reader value = entry.recurse();
            report(value.boolean());
            return true;
        }
    }
    return false;
}

/// This process's logind session: by XDG_SESSION_ID, else by PID.
std::string findSession(DBus::Connection &bus)
{
    const std::string id = Linux::environment("XDG_SESSION_ID") != nullptr ? Linux::environment("XDG_SESSION_ID") : "";
    DBus::Message request = id.empty() ? DBus::Message::methodCall(Logind::kBusName, "/org/freedesktop/login1",
                                                                   "org.freedesktop.login1.Manager", "GetSessionByPID")
                                       : DBus::Message::methodCall(Logind::kBusName, "/org/freedesktop/login1",
                                                                   "org.freedesktop.login1.Manager", "GetSession");
    DBus::Writer w(request.get());
    if (id.empty())
    {
        w.u32(static_cast<std::uint32_t>(getpid()));
    }
    else
    {
        w.str(id);
    }
    const DBus::Message reply = bus.call(request, 1000);
    if (reply.get() == nullptr)
    {
        std::lock_guard lock(g_mutex);
        g_reason = "logind has no session for this process: " + bus.lastError();
        return {};
    }
    DBus::Reader r(reply.get());
    return r.str();
}
} // namespace

namespace Logind
{
void watchOn(DBus::Connection &bus, const std::string &sessionPath)
{
    {
        std::lock_guard lock(g_mutex);
        g_path = sessionPath;
        g_locked = false;
        g_state = ServiceState::Ready;
        g_reason.clear();
    }
    const std::string base = "type='signal',sender='" + std::string(kBusName) + "',path='" + sessionPath + "'";
    bus.addMatch(base + ",interface='org.freedesktop.DBus.Properties',member='PropertiesChanged'",
                 [](DBusMessage *message) { return onPropertiesChanged(message); });
    bus.addMatch(base + ",interface='" + kSessionInterface + "'",
                 [](DBusMessage *message)
                 {
                     const char *member = dbus_message_get_member(message);
                     if (member != nullptr && std::string(member) == "Lock")
                     {
                         report(true);
                         return true;
                     }
                     if (member != nullptr && std::string(member) == "Unlock")
                     {
                         report(false);
                         return true;
                     }
                     return false;
                 });
    LOG_INFO("SessionLock: watching logind session {}\n", sessionPath);
}

bool lockedForTests()
{
    std::lock_guard lock(g_mutex);
    return g_locked;
}

void resetForTests()
{
    std::lock_guard lock(g_mutex);
    g_path.clear();
    g_locked = false;
    g_state = ServiceState::Unavailable;
    g_reason = "not watching";
}
} // namespace Logind

namespace
{
/// A screen saver or a blank screen is a lock for what the screen text mode
/// reads (spec 067 FR-015): GNOME's shield says so on org.gnome.ScreenSaver
/// (logind's LockedHint can stay false while it is up), KDE and others on
/// org.freedesktop.ScreenSaver. The same pause as a lock.
void watchScreenSaver()
{
    DBus::Connection *session = DBus::Connection::session();
    if (session == nullptr)
    {
        return;
    }
    for (const char *interface : {"org.gnome.ScreenSaver", "org.freedesktop.ScreenSaver"})
    {
        session->addMatch(std::string("type='signal',interface='") + interface + "',member='ActiveChanged'",
                          [](DBusMessage *message)
                          {
                              const char *member = dbus_message_get_member(message);
                              if (member == nullptr || std::string(member) != "ActiveChanged")
                              {
                                  return false;
                              }
                              report(DBus::Reader(message).boolean());
                              return true;
                          });
    }
    LOG_INFO("SessionLock: watching the screen saver's ActiveChanged\n");
}
} // namespace

namespace SessionLock
{
void watch()
{
    watchScreenSaver();
    DBus::Connection *bus = DBus::Connection::system();
    if (bus == nullptr)
    {
        std::lock_guard lock(g_mutex);
        g_reason = "no system bus: the session lock is not known";
        LOG_INFO("SessionLock: {}\n", g_reason);
        return;
    }
    const std::string path = findSession(*bus);
    if (path.empty())
    {
        std::lock_guard lock(g_mutex);
        LOG_INFO("SessionLock: {}\n", g_reason);
        return;
    }
    Logind::watchOn(*bus, path);
    std::lock_guard lock(g_mutex);
    g_bus = bus;
}

ServiceState state()
{
    std::lock_guard lock(g_mutex);
    return g_state;
}
} // namespace SessionLock

void Linux::dispatchSystemBus()
{
    DBus::Connection *bus = nullptr;
    {
        std::lock_guard lock(g_mutex);
        bus = g_bus;
    }
    if (bus != nullptr)
    {
        bus->dispatch();
    }
}

ServiceChoice Linux::sessionLockChoice()
{
    std::lock_guard lock(g_mutex);
    return {"SessionLock", "logind", g_state, g_state == ServiceState::Ready ? "watching " + g_path : g_reason};
}

} // namespace Kaiwa::Platform
