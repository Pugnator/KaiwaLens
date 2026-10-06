/// @file portal.hh
/// @brief What the xdg-desktop-portal clients share (spec 026 US4, research
/// R5 and R6): the bus name and object, request tokens, the Request object
/// whose Response signal answers a portal call, and the Registry that names
/// this application to the portal.
///
/// A portal call returns at once with the path of a Request object; the
/// real answer comes later as that object's Response signal, on the session
/// bus, which Platform::pump() dispatches. waitResponse() pumps the bus
/// itself, so a caller on the main thread can wait for a dialog the learner
/// is answering.
#pragma once

#include "dbus.hh"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Kaiwa::Platform::Portal
{

constexpr const char *kBusName = "org.freedesktop.portal.Desktop";
constexpr const char *kObjectPath = "/org/freedesktop/portal/desktop";

/// One ScreenCast stream as Start's response lists it.
struct Stream
{
    std::uint32_t nodeId = 0;
    int32_t x = 0; ///< position (ii), the desktop's logical coordinates
    int32_t y = 0;
    int32_t width = 0; ///< size (ii), likewise
    int32_t height = 0;
    std::uint32_t sourceType = 0;
};

/// A Response's results (a{sv}), read as far as a caller needs.
struct Response
{
    bool arrived = false;
    std::uint32_t code = 2; ///< 0 success, 1 the learner cancelled, 2 an error
    std::map<std::string, std::string> strings;
    std::map<std::string, std::uint32_t> numbers;
    std::vector<Stream> streams;
};

/// A fresh token for handle_token / session_handle_token.
std::string newToken();

/// The Request object path the portal will answer on for @p token from
/// this connection: /org/freedesktop/portal/desktop/request/<sender>/<token>.
std::string requestPath(DBus::Connection &bus, const std::string &token);

/// Register interest in the Response of @p path. Call before the portal
/// call that produces it, so a fast answer is not missed.
void expectResponse(DBus::Connection &bus, const std::string &path);

/// Pump the bus until the Response for @p path arrives or @p timeoutMs
/// passes; an un-arrived Response has code 2 and arrived == false.
Response waitResponse(DBus::Connection &bus, const std::string &path, int32_t timeoutMs);

/// The Response for @p path if it has arrived (taken), without waiting:
/// for a caller that pumps the bus itself, from Platform::pump().
bool tryTakeResponse(const std::string &path, Response &out);

/// Forget an expected Response that will not be waited for.
void forgetResponse(const std::string &path);

/// Registry.Register(@p appId): the first portal call of the process. False
/// with @p reason when the portal has no Registry, the desktop entry is not
/// installed, or it was already called.
bool registerApp(DBus::Connection &bus, const std::string &appId, std::string &reason);

/// The one Response match for this connection, installed once.
void installResponseMatch(DBus::Connection &bus);

} // namespace Kaiwa::Platform::Portal
