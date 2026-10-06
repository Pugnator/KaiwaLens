/// @file portal.cc
/// @brief The portal request machinery (portal.hh).

#include "portal.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>

namespace Kaiwa::Platform::Portal
{

namespace
{
std::mutex g_mutex;
/// Responses by Request path: expected (not yet arrived) and arrived.
std::map<std::string, Response> g_responses;
bool g_matchInstalled = false;

void readStreams(DBus::Reader streams, Response &response)
{
    // a(ua{sv})
    while (!streams.atEnd())
    {
        DBus::Reader entry = streams.recurse();
        Stream stream;
        stream.nodeId = entry.u32();
        DBus::Reader props = entry.recurse();
        while (!props.atEnd())
        {
            DBus::Reader prop = props.recurse();
            const std::string key = prop.str();
            DBus::Reader value = prop.recurse();
            if (key == "position" || key == "size")
            {
                DBus::Reader pair = value.recurse();
                const int32_t a = pair.i32();
                const int32_t b = pair.i32();
                if (key == "position")
                {
                    stream.x = a;
                    stream.y = b;
                }
                else
                {
                    stream.width = a;
                    stream.height = b;
                }
            }
            else if (key == "source_type")
            {
                stream.sourceType = value.u32();
            }
        }
        response.streams.push_back(stream);
    }
}

void readResults(DBus::Reader results, Response &response)
{
    while (!results.atEnd())
    {
        DBus::Reader entry = results.recurse();
        const std::string key = entry.str();
        DBus::Reader value = entry.recurse();
        switch (value.type())
        {
        case DBUS_TYPE_STRING:
        case DBUS_TYPE_OBJECT_PATH:
            response.strings[key] = value.str();
            break;
        case DBUS_TYPE_UINT32:
            response.numbers[key] = value.u32();
            break;
        case DBUS_TYPE_ARRAY:
            if (key == "streams")
            {
                readStreams(value.recurse(), response);
            }
            break;
        default:
            break;
        }
    }
}
} // namespace

std::string newToken()
{
    static std::atomic<uint32_t> counter{0};
    uint32_t salt = 0;
    {
        static std::mt19937 rng{std::random_device{}()};
        std::lock_guard lock(g_mutex);
        salt = static_cast<uint32_t>(rng());
    }
    return "kaiwa" + std::to_string(counter.fetch_add(1)) + "_" + std::to_string(salt);
}

std::string requestPath(DBus::Connection &bus, const std::string &token)
{
    // The sender's unique name with ':' dropped and '.' as '_', as the
    // Request documentation has it.
    const std::string sender = bus.uniqueName();
    std::string path = "/org/freedesktop/portal/desktop/request/";
    for (const char c : sender)
    {
        if (c == ':')
        {
            continue;
        }
        path += c == '.' ? '_' : c;
    }
    return path + "/" + token;
}

void installResponseMatch(DBus::Connection &bus)
{
    std::lock_guard lock(g_mutex);
    if (g_matchInstalled)
    {
        return;
    }
    g_matchInstalled = true;
    bus.addMatch("type='signal',interface='org.freedesktop.portal.Request',member='Response'",
                 [](DBusMessage *message)
                 {
                     // Every signal on the connection reaches every handler:
                     // this one keeps to its own.
                     const char *interface = dbus_message_get_interface(message);
                     const char *member = dbus_message_get_member(message);
                     const char *path = dbus_message_get_path(message);
                     if (interface == nullptr || member == nullptr || path == nullptr ||
                         std::strcmp(interface, "org.freedesktop.portal.Request") != 0 ||
                         std::strcmp(member, "Response") != 0)
                     {
                         return false;
                     }
                     std::lock_guard inner(g_mutex);
                     auto found = g_responses.find(path);
                     if (found == g_responses.end())
                     {
                         return false;
                     }
                     Response &response = found->second;
                     DBus::Reader args(message);
                     response.code = args.u32();
                     readResults(args.recurse(), response);
                     response.arrived = true;
                     return true;
                 });
}

void expectResponse(DBus::Connection &bus, const std::string &path)
{
    installResponseMatch(bus);
    std::lock_guard lock(g_mutex);
    g_responses[path] = Response{};
}

bool tryTakeResponse(const std::string &path, Response &out)
{
    std::lock_guard lock(g_mutex);
    auto found = g_responses.find(path);
    if (found == g_responses.end() || !found->second.arrived)
    {
        return false;
    }
    out = found->second;
    g_responses.erase(found);
    return true;
}

void forgetResponse(const std::string &path)
{
    std::lock_guard lock(g_mutex);
    g_responses.erase(path);
}

Response waitResponse(DBus::Connection &bus, const std::string &path, int32_t timeoutMs)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;)
    {
        bus.dispatch();
        Response response;
        if (tryTakeResponse(path, response))
        {
            return response;
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            forgetResponse(path);
            return Response{};
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

bool registerApp(DBus::Connection &bus, const std::string &appId, std::string &reason)
{
    DBus::Message request =
        DBus::Message::methodCall(kBusName, kObjectPath, "org.freedesktop.host.portal.Registry", "Register");
    DBus::Writer args(request.get());
    args.str(appId);
    args.array("{sv}", [](DBus::Writer &) {});
    // The first call may start xdg-desktop-portal: two seconds is its budget [H].
    const DBus::Message reply = bus.call(request, 2000);
    if (!reply)
    {
        reason = bus.lastError();
        return false;
    }
    return true;
}

} // namespace Kaiwa::Platform::Portal
