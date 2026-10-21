/// @file portal_globalshortcuts.cc
/// @brief The GlobalShortcuts portal client (portal_globalshortcuts.hh).

#include "kaiwa/platform/session.hh"
#include "portal_globalshortcuts.hh"

#include "kaiwa/platform/events.hh"
#include "kaiwa/platform/platform.hh"
#include "portal.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>

namespace Kaiwa::Platform::PortalShortcuts
{

namespace
{
constexpr const char *kInterface = "org.freedesktop.portal.GlobalShortcuts";
constexpr const char *kPrefix = "kaiwa-";
/// The binds of a start-up arrive one after another; this long after the
/// last one they are sent as one set [H].
constexpr auto kSettle = std::chrono::milliseconds(300);

std::mutex g_mutex;
std::string g_handle;
/// The session whose Activated signals count. Read by the signal handler
/// without g_mutex (the handler runs while the bus is pumped under it).
std::mutex g_activeMutex;
std::string g_activeHandle;
/// A bind request has been answered with success on g_handle. GNOME refuses
/// a second BindShortcuts on the same session (seen on GNOME 50: the answer
/// is "refused" within 15 ms), so a changed set goes to a fresh session.
bool g_everBound = false;
std::map<int32_t, Combo> g_bindings;
bool g_dirty = false;
std::chrono::steady_clock::time_point g_lastBind;
std::string g_pendingRequest;
ServiceState g_state = ServiceState::Unavailable;
std::string g_lastRefusal;
bool g_watching = false;

DBus::Connection *bus()
{
    return DBus::Connection::session();
}

/// The hotkey id in a portal shortcut id; -1 when it is not ours.
int32_t idOf(const std::string &shortcut)
{
    if (shortcut.rfind(kPrefix, 0) != 0)
    {
        return -1;
    }
    try
    {
        return std::stoi(shortcut.substr(std::strlen(kPrefix)));
    }
    catch (const std::exception &)
    {
        return -1;
    }
}
} // namespace

std::string shortcutId(int32_t id)
{
    return kPrefix + std::to_string(id);
}

bool createSession(DBus::Connection &connection, std::string &handle, std::string &error)
{
    const std::string token = Portal::newToken();
    const std::string sessionToken = Portal::newToken();
    const std::string expected = Portal::requestPath(connection, token);
    Portal::expectResponse(connection, expected);
    DBus::Message call = DBus::Message::methodCall(Portal::kBusName, Portal::kObjectPath, kInterface, "CreateSession");
    DBus::Writer args(call.get());
    args.array("{sv}",
               [&](DBus::Writer &options)
               {
                   options.entry("handle_token", "s", [&](DBus::Writer &v) { v.str(token); });
                   options.entry("session_handle_token", "s", [&](DBus::Writer &v) { v.str(sessionToken); });
               });
    const DBus::Message reply = connection.call(call, 5000);
    if (!reply)
    {
        Portal::forgetResponse(expected);
        error = "CreateSession: " + connection.lastError();
        return false;
    }
    std::string path = DBus::Reader(reply.get()).str();
    if (path.empty())
    {
        path = expected;
    }
    else if (path != expected)
    {
        Portal::forgetResponse(expected);
        Portal::expectResponse(connection, path);
    }
    const Portal::Response response = Portal::waitResponse(connection, path, 5000);
    if (!response.arrived || response.code != 0)
    {
        error = response.arrived ? "CreateSession was refused (" + std::to_string(response.code) + ")"
                                 : "CreateSession: no answer from the portal";
        return false;
    }
    const auto found = response.strings.find("session_handle");
    if (found == response.strings.end() || found->second.empty())
    {
        error = "CreateSession gave no session";
        return false;
    }
    handle = found->second;
    return true;
}

bool requestBind(DBus::Connection &connection, const std::string &handle,
                 const std::vector<std::pair<int32_t, Combo>> &bindings, std::string &requestPath, std::string &error)
{
    const std::string token = Portal::newToken();
    requestPath = Portal::requestPath(connection, token);
    Portal::expectResponse(connection, requestPath);
    DBus::Message call = DBus::Message::methodCall(Portal::kBusName, Portal::kObjectPath, kInterface, "BindShortcuts");
    DBus::Writer args(call.get());
    args.objectPath(handle);
    args.array("(sa{sv})",
               [&](DBus::Writer &list)
               {
                   for (const auto &[id, combo] : bindings)
                   {
                       list.structure(
                           [&](DBus::Writer &shortcut)
                           {
                               shortcut.str(shortcutId(id));
                               shortcut.array("{sv}",
                                              [&](DBus::Writer &props)
                                              {
                                                  // What the desktop's dialog shows for it, and
                                                  // the key the settings name.
                                                  props.entry("description", "s", [&](DBus::Writer &v)
                                                              { v.str("KaiwaLens: " + combo.text); });
                                                  props.entry("preferred_trigger", "s",
                                                              [&](DBus::Writer &v) { v.str(toPortalTrigger(combo)); });
                                              });
                           });
                   }
               });
    args.str(""); // parent window: none the portal could use
    args.array("{sv}", [&](DBus::Writer &options)
               { options.entry("handle_token", "s", [&](DBus::Writer &v) { v.str(token); }); });
    const DBus::Message reply = connection.call(call, 5000);
    if (!reply)
    {
        Portal::forgetResponse(requestPath);
        error = "BindShortcuts: " + connection.lastError();
        return false;
    }
    const std::string path = DBus::Reader(reply.get()).str();
    if (!path.empty() && path != requestPath)
    {
        Portal::forgetResponse(requestPath);
        requestPath = path;
        Portal::expectResponse(connection, requestPath);
    }
    return true;
}

void setActiveHandle(const std::string &handle)
{
    std::lock_guard lock(g_activeMutex);
    g_activeHandle = handle;
}

void watchActivated(DBus::Connection &connection)
{
    connection.addMatch("type='signal',interface='org.freedesktop.portal.GlobalShortcuts',member='Activated'",
                        [](DBusMessage *message)
                        {
                            const char *interface = dbus_message_get_interface(message);
                            const char *member = dbus_message_get_member(message);
                            if (interface == nullptr || member == nullptr || std::strcmp(interface, kInterface) != 0 ||
                                std::strcmp(member, "Activated") != 0)
                            {
                                return false;
                            }
                            DBus::Reader args(message);
                            const std::string session = args.str();
                            const std::string shortcut = args.str();
                            {
                                std::lock_guard lock(g_activeMutex);
                                if (session != g_activeHandle)
                                {
                                    return false;
                                }
                            }
                            const int32_t id = idOf(shortcut);
                            if (id < 0)
                            {
                                return false;
                            }
                            // A held key repeats Activated; one press is one toggle.
                            static std::mutex repeatMutex;
                            static std::map<int32_t, std::chrono::steady_clock::time_point> lastPress;
                            {
                                std::lock_guard lock(repeatMutex);
                                const auto now = std::chrono::steady_clock::now();
                                auto [it, fresh] = lastPress.try_emplace(id, now);
                                if (!fresh)
                                {
                                    const bool repeat = now - it->second < std::chrono::milliseconds(400);
                                    it->second = now;
                                    if (repeat)
                                    {
                                        return true;
                                    }
                                }
                            }
                            LOG_DEBUG("Hotkeys (portal): {} activated\n", shortcut);
                            post(HotkeyPressed{id, HotkeySource::Portal});
                            return true;
                        });
}

void start()
{
    std::lock_guard lock(g_mutex);
    if (!g_handle.empty())
    {
        return;
    }
    DBus::Connection *connection = bus();
    if (connection == nullptr)
    {
        g_lastRefusal = "no session bus";
        g_state = ServiceState::Unavailable;
        return;
    }
    std::string error;
    if (!createSession(*connection, g_handle, error))
    {
        g_lastRefusal = error;
        g_state = ServiceState::Unavailable;
        LOG_INFO("Hotkeys (portal): {}\n", error);
        return;
    }
    setActiveHandle(g_handle);
    if (!g_watching)
    {
        watchActivated(*connection);
        g_watching = true;
    }
    g_state = ServiceState::WaitingPermission;
    LOG_INFO("Hotkeys (portal): GlobalShortcuts session {}\n", g_handle);
}

bool bind(int32_t id, const Combo &combo)
{
    std::lock_guard lock(g_mutex);
    if (g_handle.empty())
    {
        return false;
    }
    g_bindings[id] = combo;
    g_dirty = true;
    g_lastBind = std::chrono::steady_clock::now();
    return true;
}

void unbind(int32_t id)
{
    std::lock_guard lock(g_mutex);
    if (g_bindings.erase(id) > 0)
    {
        g_dirty = true;
        g_lastBind = std::chrono::steady_clock::now();
    }
}

std::string lastRefusal()
{
    std::lock_guard lock(g_mutex);
    return g_lastRefusal;
}

ServiceState state()
{
    std::lock_guard lock(g_mutex);
    return g_state;
}

void flush()
{
    std::lock_guard lock(g_mutex);
    if (g_handle.empty())
    {
        return;
    }
    DBus::Connection *connection = bus();
    if (connection == nullptr)
    {
        return;
    }
    if (!g_pendingRequest.empty())
    {
        Portal::Response response;
        if (!Portal::tryTakeResponse(g_pendingRequest, response))
        {
            return;
        }
        g_pendingRequest.clear();
        if (response.code == 0)
        {
            g_everBound = true;
            g_state = ServiceState::Ready;
            g_lastRefusal.clear();
            LOG_INFO("Hotkeys (portal): {} shortcuts bound\n", g_bindings.size());
        }
        else
        {
            g_state = ServiceState::Refused;
            g_lastRefusal =
                Refusal::withCode(Refusal::ShortcutRefused, response.code == 1 ? "the shortcuts dialog was cancelled"
                                                                               : "the desktop refused the shortcuts");
            LOG_ERROR("Hotkeys (portal): {}\n", g_lastRefusal);
            post(ServiceStateChanged{"Hotkeys", g_state, g_lastRefusal});
        }
    }
    if (!g_dirty || std::chrono::steady_clock::now() - g_lastBind < kSettle)
    {
        return;
    }
    g_dirty = false;
    std::vector<std::pair<int32_t, Combo>> bindings(g_bindings.begin(), g_bindings.end());
    std::string error;
    if (g_everBound)
    {
        // A changed set (the screen text mode comes on or goes off): the old
        // session is closed and a new one takes the whole set, because the
        // desktop refuses a second BindShortcuts on one session.
        connection->send(
            DBus::Message::methodCall(Portal::kBusName, g_handle.c_str(), "org.freedesktop.portal.Session", "Close"));
        g_handle.clear();
        g_everBound = false;
        setActiveHandle({});
        if (!createSession(*connection, g_handle, error))
        {
            g_state = ServiceState::Unavailable;
            g_lastRefusal = error;
            LOG_ERROR("Hotkeys (portal): {}\n", error);
            post(ServiceStateChanged{"Hotkeys", g_state, g_lastRefusal});
            return;
        }
        setActiveHandle(g_handle);
        LOG_INFO("Hotkeys (portal): a new GlobalShortcuts session {} for the changed set\n", g_handle);
    }
    if (!requestBind(*connection, g_handle, bindings, g_pendingRequest, error))
    {
        g_pendingRequest.clear();
        g_state = ServiceState::Unavailable;
        g_lastRefusal = error;
        LOG_ERROR("Hotkeys (portal): {}\n", error);
        post(ServiceStateChanged{"Hotkeys", g_state, g_lastRefusal});
        return;
    }
    g_state = ServiceState::WaitingPermission;
    for (const auto &[id, combo] : bindings)
    {
        LOG_INFO("Hotkeys (portal): {} asks for {}\n", shortcutId(id), toPortalTrigger(combo));
    }
}

void stop()
{
    std::lock_guard lock(g_mutex);
    if (g_handle.empty())
    {
        return;
    }
    if (DBus::Connection *connection = bus())
    {
        connection->send(
            DBus::Message::methodCall(Portal::kBusName, g_handle.c_str(), "org.freedesktop.portal.Session", "Close"));
    }
    if (!g_pendingRequest.empty())
    {
        Portal::forgetResponse(g_pendingRequest);
        g_pendingRequest.clear();
    }
    g_handle.clear();
    setActiveHandle({});
    g_everBound = false;
    g_bindings.clear();
    g_dirty = false;
    g_state = ServiceState::Unavailable;
}

} // namespace Kaiwa::Platform::PortalShortcuts
