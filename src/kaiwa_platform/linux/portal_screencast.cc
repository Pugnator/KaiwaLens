/// @file portal_screencast.cc
/// @brief The ScreenCast portal client (portal_screencast.hh).

#include "portal_screencast.hh"

#include "kaiwa/platform/capture_mapping.hh"
#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/platform.hh"
#include "linux_internal.hh"
#include "pipewire_stream.hh"

#include "logger/log.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <functional>
#include <mutex>

namespace Kaiwa::Platform::PortalCapture
{

namespace
{
constexpr const char *kInterface = "org.freedesktop.portal.ScreenCast";
/// How long the streams stay open after the last grab [H]: a run of
/// captures reuses them; a quiet learner does not keep the screen shared.
constexpr auto kKeepAlive = std::chrono::seconds(15);
/// The learner may take a while over the dialog.
constexpr int kDialogTimeoutMs = 120000;

std::mutex g_mutex;
Session g_session;
PipeWire::Streams g_streams;
ServiceState g_state = ServiceState::Unavailable;
std::string g_lastError;
std::chrono::steady_clock::time_point g_lastGrab;

Image fail(const std::string &why)
{
    LOG_ERROR("ScreenCapture (portal): {}\n", why);
    g_lastError = why;
    return {};
}

/// The portal call @p method with @p body as its arguments, its Response
/// awaited @p timeoutMs. False with @p error when the call or the wait
/// failed; the Response's code is the caller's to read.
bool request(DBus::Connection &bus, const char *method,
             const std::function<void(DBus::Writer &, const std::string &)> &body, int timeoutMs,
             Portal::Response &response, std::string &error)
{
    const std::string token = Portal::newToken();
    const std::string expected = Portal::requestPath(bus, token);
    Portal::expectResponse(bus, expected);
    DBus::Message call = DBus::Message::methodCall(Portal::kBusName, Portal::kObjectPath, kInterface, method);
    DBus::Writer args(call.get());
    body(args, token);
    const DBus::Message reply = bus.call(call, 5000);
    if (!reply)
    {
        Portal::forgetResponse(expected);
        error = std::string(method) + ": " + bus.lastError();
        return false;
    }
    // The portal names the Request object; an older one may not follow
    // the token convention.
    std::string path = DBus::Reader(reply.get()).str();
    if (path.empty())
    {
        path = expected;
    }
    else if (path != expected)
    {
        Portal::forgetResponse(expected);
        Portal::expectResponse(bus, path);
    }
    response = Portal::waitResponse(bus, path, timeoutMs);
    if (!response.arrived)
    {
        error = std::string(method) + ": no answer from the portal";
        return false;
    }
    return true;
}

std::filesystem::path tokenFile()
{
    return Locations::get(LocationRole::Config) / "screencast.token";
}

std::string readToken()
{
    std::ifstream in(tokenFile());
    std::string token;
    std::getline(in, token);
    return token;
}

void writeToken(const std::string &token)
{
    std::ofstream out(tokenFile(), std::ios::trunc);
    out << token << '\n';
}

void release(DBus::Connection *bus)
{
    g_streams.close();
    if (bus != nullptr && !g_session.handle.empty())
    {
        closeSession(*bus, g_session.handle);
    }
    g_session = Session{};
}
} // namespace

bool startSession(DBus::Connection &bus, int portalVersion, const std::string &restoreToken, int startTimeoutMs,
                  Session &out, ServiceState &state, std::string &error)
{
    out = Session{};
    state = ServiceState::Unavailable;
    Portal::Response response;

    const std::string sessionToken = Portal::newToken();
    if (!request(
            bus, "CreateSession",
            [&](DBus::Writer &args, const std::string &token)
            {
                args.array("{sv}",
                           [&](DBus::Writer &options)
                           {
                               options.entry("handle_token", "s", [&](DBus::Writer &v) { v.str(token); });
                               options.entry("session_handle_token", "s",
                                             [&](DBus::Writer &v) { v.str(sessionToken); });
                           });
            },
            5000, response, error))
    {
        return false;
    }
    if (response.code != 0)
    {
        error = "CreateSession was refused (" + std::to_string(response.code) + ")";
        return false;
    }
    const auto handle = response.strings.find("session_handle");
    if (handle == response.strings.end() || handle->second.empty())
    {
        error = "CreateSession gave no session";
        return false;
    }
    out.handle = handle->second;

    // Monitors only, all of them, the cursor drawn in, remembered for next
    // time.
    if (!request(
            bus, "SelectSources",
            [&](DBus::Writer &args, const std::string &token)
            {
                args.objectPath(out.handle);
                args.array("{sv}",
                           [&](DBus::Writer &options)
                           {
                               options.entry("handle_token", "s", [&](DBus::Writer &v) { v.str(token); });
                               options.entry("types", "u", [](DBus::Writer &v) { v.u32(1); });
                               options.entry("multiple", "b", [](DBus::Writer &v) { v.boolean(true); });
                               options.entry("cursor_mode", "u", [](DBus::Writer &v) { v.u32(1); });
                               if (portalVersion >= 4)
                               {
                                   options.entry("persist_mode", "u", [](DBus::Writer &v) { v.u32(2); });
                                   if (!restoreToken.empty())
                                   {
                                       options.entry("restore_token", "s",
                                                     [&](DBus::Writer &v) { v.str(restoreToken); });
                                   }
                               }
                           });
            },
            5000, response, error))
    {
        closeSession(bus, out.handle);
        return false;
    }
    if (response.code != 0)
    {
        state = ServiceState::Refused;
        error = "SelectSources was refused (" + std::to_string(response.code) + ")";
        closeSession(bus, out.handle);
        return false;
    }

    state = ServiceState::WaitingPermission;
    if (!request(
            bus, "Start",
            [&](DBus::Writer &args, const std::string &token)
            {
                args.objectPath(out.handle);
                args.str(""); // parent window: none the portal could use
                args.array("{sv}", [&](DBus::Writer &options)
                           { options.entry("handle_token", "s", [&](DBus::Writer &v) { v.str(token); }); });
            },
            startTimeoutMs, response, error))
    {
        state = ServiceState::Unavailable;
        closeSession(bus, out.handle);
        return false;
    }
    if (response.code == 1)
    {
        state = ServiceState::Refused;
        error = "the screen sharing dialog was cancelled";
        closeSession(bus, out.handle);
        return false;
    }
    if (response.code != 0)
    {
        state = ServiceState::Refused;
        error = "the desktop refused to share the screen";
        closeSession(bus, out.handle);
        return false;
    }
    out.streams = response.streams;
    if (const auto token = response.strings.find("restore_token"); token != response.strings.end())
    {
        out.restoreToken = token->second;
    }
    if (out.streams.empty())
    {
        state = ServiceState::Unavailable;
        error = "the desktop shared no screen";
        closeSession(bus, out.handle);
        return false;
    }

    DBus::Message open =
        DBus::Message::methodCall(Portal::kBusName, Portal::kObjectPath, kInterface, "OpenPipeWireRemote");
    DBus::Writer args(open.get());
    args.objectPath(out.handle);
    args.array("{sv}", [](DBus::Writer &) {});
    const DBus::Message reply = bus.call(open, 5000);
    if (!reply)
    {
        state = ServiceState::Unavailable;
        error = "OpenPipeWireRemote: " + bus.lastError();
        closeSession(bus, out.handle);
        return false;
    }
    out.pipewireFd = DBus::Reader(reply.get()).unixFd();
    if (out.pipewireFd < 0)
    {
        state = ServiceState::Unavailable;
        error = "OpenPipeWireRemote gave no descriptor";
        closeSession(bus, out.handle);
        return false;
    }
    state = ServiceState::Ready;
    return true;
}

void closeSession(DBus::Connection &bus, const std::string &handle)
{
    if (handle.empty())
    {
        return;
    }
    bus.send(DBus::Message::methodCall(Portal::kBusName, handle.c_str(), "org.freedesktop.portal.Session", "Close"));
}

int streamFor(const std::vector<Portal::Stream> &streams, const Rect &area)
{
    int best = -1;
    long long bestOverlap = 0;
    for (std::size_t i = 0; i < streams.size(); ++i)
    {
        const Portal::Stream &stream = streams[i];
        if (stream.width <= 0 || stream.height <= 0)
        {
            // No geometry: the whole desktop as far as anyone can tell.
            if (best < 0)
            {
                best = static_cast<int>(i);
            }
            continue;
        }
        const int left = std::max(area.x, stream.x);
        const int top = std::max(area.y, stream.y);
        const int right = std::min(area.x + area.width, stream.x + stream.width);
        const int bottom = std::min(area.y + area.height, stream.y + stream.height);
        if (right <= left || bottom <= top)
        {
            continue;
        }
        const long long overlap = static_cast<long long>(right - left) * (bottom - top);
        if (overlap > bestOverlap)
        {
            bestOverlap = overlap;
            best = static_cast<int>(i);
        }
    }
    return best;
}

Image grab(const Rect &area)
{
    std::lock_guard lock(g_mutex);
    if (area.empty())
    {
        return fail("an empty area was asked for");
    }
    DBus::Connection *bus = DBus::Connection::session();
    const auto portal = session().portals.find("ScreenCast");
    if (bus == nullptr || portal == session().portals.end())
    {
        g_state = ServiceState::Unavailable;
        return fail("this desktop offers no ScreenCast portal");
    }
    if (!g_streams.isOpen())
    {
        std::string reason;
        if (!PipeWire::available(reason))
        {
            g_state = ServiceState::Unavailable;
            return fail(reason);
        }
        Session fresh;
        std::string error;
        g_state = ServiceState::WaitingPermission;
        if (!startSession(*bus, portal->second, readToken(), kDialogTimeoutMs, fresh, g_state, error))
        {
            return fail(error);
        }
        if (!fresh.restoreToken.empty())
        {
            writeToken(fresh.restoreToken);
        }
        std::vector<std::uint32_t> nodes;
        for (const Portal::Stream &stream : fresh.streams)
        {
            nodes.push_back(stream.nodeId);
            LOG_INFO("ScreenCapture (portal): stream node {} at {},{} {}x{}\n", stream.nodeId, stream.x, stream.y,
                     stream.width, stream.height);
        }
        if (!g_streams.open(fresh.pipewireFd, nodes, error))
        {
            closeSession(*bus, fresh.handle);
            g_state = ServiceState::Unavailable;
            return fail(error);
        }
        g_session = fresh;
        g_state = ServiceState::Ready;
    }
    g_lastGrab = std::chrono::steady_clock::now();

    const int index = streamFor(g_session.streams, area);
    if (index < 0)
    {
        return fail("the selection lies on no shared screen");
    }
    const Portal::Stream &stream = g_session.streams[static_cast<std::size_t>(index)];
    Image frame;
    std::string error;
    // The first frame takes the stream's negotiation; later ones are there.
    if (!g_streams.latestFrame(stream.nodeId, frame, 3000, error))
    {
        return fail(error);
    }
    const Rect monitor = stream.width > 0 && stream.height > 0 ? Rect{stream.x, stream.y, stream.width, stream.height}
                                                               : Rect{stream.x, stream.y, frame.width, frame.height};
    const Rect pixels = mapAreaToImage(area, monitor, frame.width, frame.height);
    if (pixels.empty())
    {
        return fail("the selection is off the shared screen");
    }
    Image image;
    image.width = pixels.width;
    image.height = pixels.height;
    image.stride = pixels.width * 4;
    image.pixels.resize(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(image.height));
    for (int y = 0; y < pixels.height; ++y)
    {
        const std::uint8_t *in = frame.pixels.data() +
                                 static_cast<std::size_t>(pixels.y + y) * static_cast<std::size_t>(frame.stride) +
                                 static_cast<std::size_t>(pixels.x) * 4;
        std::copy_n(in, image.stride,
                    image.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride));
    }
    image.originX = std::max(area.x, monitor.x);
    image.originY = std::max(area.y, monitor.y);
    image.scale = imageScale(monitor, frame.width);
    LOG_DEBUG("ScreenCapture (portal): {}x{} at {},{} from node {} (scale {:.2f})\n", image.width, image.height,
              image.originX, image.originY, stream.nodeId, image.scale);
    g_lastError.clear();
    return image;
}

std::string lastError()
{
    std::lock_guard lock(g_mutex);
    return g_lastError;
}

ServiceState state()
{
    std::lock_guard lock(g_mutex);
    return g_state;
}

ServiceChoice choice()
{
    const auto portal = session().portals.find("ScreenCast");
    if (portal == session().portals.end())
    {
        return {"ScreenCapture", "none", ServiceState::Unavailable,
                "a Wayland session without a ScreenCast portal: nothing can read the screen"};
    }
    std::string reason;
    if (!PipeWire::available(reason))
    {
        return {"ScreenCapture", "portal-screencast", ServiceState::Unavailable, reason};
    }
    std::lock_guard lock(g_mutex);
    return {"ScreenCapture", "portal-screencast", g_state == ServiceState::Refused ? g_state : ServiceState::Ready,
            g_state == ServiceState::Refused ? g_lastError : "ScreenCast portal v" + std::to_string(portal->second)};
}

void idle()
{
    std::lock_guard lock(g_mutex);
    if (g_streams.isOpen() && std::chrono::steady_clock::now() - g_lastGrab > kKeepAlive)
    {
        LOG_INFO("ScreenCapture (portal): quiet for {} s, the screens are released\n", kKeepAlive.count());
        release(DBus::Connection::session());
    }
}

void shutdown()
{
    std::lock_guard lock(g_mutex);
    release(DBus::Connection::session());
}

} // namespace Kaiwa::Platform::PortalCapture
