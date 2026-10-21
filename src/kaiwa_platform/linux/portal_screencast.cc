/// @file portal_screencast.cc
/// @brief The ScreenCast portal client (portal_screencast.hh).

#include "kaiwa/platform/session.hh"
#include "portal_screencast.hh"

#include "kaiwa/platform/capture_mapping.hh"
#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/screen_stream.hh"
#include "linux_internal.hh"
#include "pipewire_stream.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <X11/Xlib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

namespace Kaiwa::Platform::PortalCapture
{

namespace
{
constexpr const char *kInterface = "org.freedesktop.portal.ScreenCast";
/// How long the streams stay open after the last grab [H]: a run of
/// captures reuses them; a quiet learner does not keep the screen shared.
constexpr auto kKeepAlive = std::chrono::seconds(15);
/// The learner may take a while over the dialog.
constexpr int32_t kDialogTimeoutMs = 120000;

std::mutex g_mutex;
Session g_session;
PipeWire::Streams g_streams;
ServiceState g_state = ServiceState::Unavailable;
std::string g_lastError;
std::chrono::steady_clock::time_point g_lastGrab;
AskLatch g_ask;          ///< no dialog again until the learner acts (T021)
bool g_hadFrame = false; ///< the open session has delivered a frame

/// The X root window's size: the coordinates XWayland gives our windows,
/// and so the selection's. A connection of the capture's own, under
/// g_mutex (GLFW's belongs to the main thread, and a watch grabs from its
/// worker). False when there is no X server.
bool xRootSize(int32_t &width, int32_t &height)
{
    static ::Display *display = XOpenDisplay(nullptr);
    if (display == nullptr)
    {
        return false;
    }
    XWindowAttributes root{};
    if (XGetWindowAttributes(display, DefaultRootWindow(display), &root) == 0)
    {
        return false;
    }
    width = root.width;
    height = root.height;
    return width > 0 && height > 0;
}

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
             const std::function<void(DBus::Writer &, const std::string &)> &body, int32_t timeoutMs,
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

bool startSession(DBus::Connection &bus, int32_t portalVersion, const std::string &restoreToken, int32_t startTimeoutMs,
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

    // Monitors only, all of them, the cursor left out of the pixels (it would
    // stand in front of the text to be read), remembered for next time. As
    // metadata (4) when the desktop offers that, so the stream can say where
    // the pointer is (spec 067); else hidden (1).
    const int64_t cursorModes =
        DBus::propertyInt(bus, Portal::kBusName, Portal::kObjectPath, kInterface, "AvailableCursorModes");
    const uint32_t cursorMode = cursorModes >= 0 && (cursorModes & 4) != 0 ? 4u : 1u;
    LOG_INFO("ScreenCapture (portal): AvailableCursorModes {}, asking for cursor_mode {}\n", cursorModes, cursorMode);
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
                               options.entry("cursor_mode", "u", [cursorMode](DBus::Writer &v) { v.u32(cursorMode); });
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
        error = Refusal::withCode(Refusal::ScreenDenied,
                                  "SelectSources was refused (" + std::to_string(response.code) + ")");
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
        error = Refusal::withCode(Refusal::ScreenDenied, "the screen sharing dialog was cancelled");
        closeSession(bus, out.handle);
        return false;
    }
    if (response.code != 0)
    {
        state = ServiceState::Refused;
        error = Refusal::withCode(Refusal::ScreenDenied, "the desktop refused to share the screen");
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

int32_t streamFor(const std::vector<Portal::Stream> &streams, const Rect &area)
{
    int32_t best = -1;
    int64_t bestOverlap = 0;
    for (std::size_t i = 0; i < streams.size(); ++i)
    {
        const Portal::Stream &stream = streams[i];
        if (stream.width <= 0 || stream.height <= 0)
        {
            // No geometry: the whole desktop as far as anyone can tell.
            if (best < 0)
            {
                best = static_cast<int32_t>(i);
            }
            continue;
        }
        const int32_t left = std::max(area.x, stream.x);
        const int32_t top = std::max(area.y, stream.y);
        const int32_t right = std::min(area.x + area.width, stream.x + stream.width);
        const int32_t bottom = std::min(area.y + area.height, stream.y + stream.height);
        if (right <= left || bottom <= top)
        {
            continue;
        }
        const int64_t overlap = static_cast<int64_t>(right - left) * (bottom - top);
        if (overlap > bestOverlap)
        {
            bestOverlap = overlap;
            best = static_cast<int32_t>(i);
        }
    }
    return best;
}


/// The portal session and its PipeWire streams, opened if they are not: with
/// the sharing dialog when the token does not cover it. Under g_mutex. False
/// with g_lastError (or g_state Refused after a refusal, said once).
static bool ensureOpen(DBus::Connection &bus, int32_t portalVersion)
{
    if (!g_streams.isOpen() && !g_ask.mayAsk())
    {
        // Refused or revoked: asked again only on the learner's next action,
        // never by a Watch tick (contracts/refusal-codes.md rule 2).
        g_state = ServiceState::Refused;
        return false;
    }
    if (!g_streams.isOpen())
    {
        std::string reason;
        if (!PipeWire::available(reason))
        {
            g_state = ServiceState::Unavailable;
            fail(reason);
            return false;
        }
        Session fresh;
        std::string error;
        g_state = ServiceState::WaitingPermission;
        if (!startSession(bus, portalVersion, readToken(), kDialogTimeoutMs, fresh, g_state, error))
        {
            if (g_state == ServiceState::Refused)
            {
                g_ask.refused();
            }
            fail(error);
            return false;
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
            closeSession(bus, fresh.handle);
            g_state = ServiceState::Unavailable;
            fail(error);
            return false;
        }
        g_session = fresh;
        g_state = ServiceState::Ready;
        g_hadFrame = false;
    }
    return true;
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
    if (!ensureOpen(*bus, portal->second))
    {
        return {};
    }
    g_lastGrab = std::chrono::steady_clock::now();

    // The selection is in XWayland's coordinates, the streams in the
    // desktop's logical ones; on a scaled GNOME desktop the first are the
    // second times a whole factor (capture_mapping.hh). The X root's width
    // over the streams' bounding box says by how much.
    std::vector<Rect> rects;
    for (const Portal::Stream &s : g_session.streams)
    {
        rects.push_back({s.x, s.y, s.width, s.height});
    }
    const Rect layout = boundingBox(rects);
    float factor = 1.0f;
    if (int32_t rootWidth = 0, rootHeight = 0; !layout.empty() && xRootSize(rootWidth, rootHeight))
    {
        factor = static_cast<float>(rootWidth) / static_cast<float>(layout.width);
    }
    const Rect logical = std::abs(factor - 1.0f) < 0.01f ? area : toLogical(area, layout, factor);
    if (logical != area)
    {
        LOG_DEBUG("ScreenCapture (portal): the selection {},{} {}x{} is {},{} {}x{} on the portal's layout (x{:.2f})\n",
                  area.x, area.y, area.width, area.height, logical.x, logical.y, logical.width, logical.height, factor);
    }

    const int32_t index = streamFor(g_session.streams, logical);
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
        if (g_hadFrame)
        {
            // A stream that was sending and has stopped: the desktop's "stop
            // sharing". Released, said once, and not asked for again until
            // the learner acts (spec 032 T021).
            release(bus);
            g_state = ServiceState::Refused;
            g_ask.refused();
            return fail(
                Refusal::withCode(Refusal::ScreenRevoked, "the desktop stopped sharing the screen (" + error + ")"));
        }
        return fail(error);
    }
    g_hadFrame = true;
    const Rect monitor = stream.width > 0 && stream.height > 0 ? Rect{stream.x, stream.y, stream.width, stream.height}
                                                               : Rect{stream.x, stream.y, frame.width, frame.height};
    const Rect pixels = mapAreaToImage(logical, monitor, frame.width, frame.height);
    if (pixels.empty())
    {
        return fail("the selection is off the shared screen");
    }
    Image cut;
    cut.width = pixels.width;
    cut.height = pixels.height;
    cut.stride = pixels.width * 4;
    cut.pixels.resize(static_cast<std::size_t>(cut.stride) * static_cast<std::size_t>(cut.height));
    for (int32_t y = 0; y < pixels.height; ++y)
    {
        const std::uint8_t *in = frame.pixels.data() +
                                 static_cast<std::size_t>(pixels.y + y) * static_cast<std::size_t>(frame.stride) +
                                 static_cast<std::size_t>(pixels.x) * 4;
        std::copy_n(in, cut.stride,
                    cut.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(cut.stride));
    }
    // One pixel per desktop unit, as on X11 and Windows: the application
    // places the popups by the image's pixels from the selection's corner.
    const Rect onScreen =
        mapImageToArea(pixels, monitor, frame.width, frame.height); // logical, the part on this screen
    const Rect desktop = std::abs(factor - 1.0f) < 0.01f ? onScreen : fromLogical(onScreen, layout, factor);
    Image image = resampled(cut, desktop.width, desktop.height);
    image.originX = desktop.x;
    image.originY = desktop.y;
    image.scale = 1.0f;
    LOG_DEBUG("ScreenCapture (portal): {}x{} pixels of node {} as {}x{} at {},{}\n", cut.width, cut.height,
              stream.nodeId, image.width, image.height, image.originX, image.originY);
    g_lastError.clear();
    return image;
}

namespace
{
/// The streams' bounding box in the portal's logical layout, and the factor
/// from it to XWayland's coordinates (the same sums grab() makes).
struct Layout
{
    Rect box;
    float factor = 1.0f;
    bool scaled() const
    {
        return std::abs(factor - 1.0f) >= 0.01f;
    }
};

Layout currentLayout()
{
    std::vector<Rect> rects;
    for (const Portal::Stream &s : g_session.streams)
    {
        rects.push_back({s.x, s.y, s.width, s.height});
    }
    Layout layout;
    layout.box = boundingBox(rects);
    if (int32_t rootWidth = 0, rootHeight = 0; !layout.box.empty() && xRootSize(rootWidth, rootHeight))
    {
        layout.factor = static_cast<float>(rootWidth) / static_cast<float>(layout.box.width);
    }
    return layout;
}

Rect toDesktop(const Rect &logical, const Layout &layout)
{
    return layout.scaled() ? fromLogical(logical, layout.box, layout.factor) : logical;
}

/// The stream being followed (its index in g_session.streams), -1 for none,
/// and the last PipeWire sequence taken from it.
Image g_desktopImage; ///< the followed monitor in desktop units, kept current
int32_t g_nativeWidth = 0;
int32_t g_nativeHeight = 0;
int32_t g_followed = -1;
uint64_t g_followedSequence = 0;
uint64_t g_outSequence = 0;

/// The portal-layout rectangle of the desktop point @p point.
Rect toLogicalPoint(ScreenStream::Point point, const Layout &layout)
{
    const Rect one{point.x, point.y, 1, 1};
    return layout.scaled() ? toLogical(one, layout.box, layout.factor) : one;
}

Rect streamRect(const Portal::Stream &stream)
{
    return Rect{stream.x, stream.y, stream.width, stream.height};
}
} // namespace

bool streamFollow(ScreenStream::Point point)
{
    std::lock_guard lock(g_mutex);
    DBus::Connection *bus = DBus::Connection::session();
    const auto portal = session().portals.find("ScreenCast");
    if (bus == nullptr || portal == session().portals.end())
    {
        g_state = ServiceState::Unavailable;
        fail("This desktop cannot share the screen.");
        return false;
    }
    if (!ensureOpen(*bus, portal->second))
    {
        if (g_lastError.empty())
        {
            g_lastError = "Screen sharing was refused.";
        }
        return false;
    }
    g_lastGrab = std::chrono::steady_clock::now();
    const Layout layout = currentLayout();
    const Rect logical = toLogicalPoint(point, layout);
    const int32_t index = streamFor(g_session.streams, logical);
    if (index < 0)
    {
        g_lastError = "This screen isn't shared.";
        return false;
    }
    if (index != g_followed)
    {
        g_followed = index;
        g_followedSequence = 0;
        g_desktopImage = Image{};
        LOG_INFO("[screen text] portal stream on node {}\n", g_session.streams[static_cast<std::size_t>(index)].nodeId);
    }
    g_lastError.clear();
    return true;
}

std::optional<ScreenStream::Frame> streamNext(uint64_t, std::chrono::milliseconds wait)
{
    std::lock_guard lock(g_mutex);
    if (!g_streams.isOpen())
    {
        g_followed = -1; // released (a quiet spell, a stop): follow() starts the count again
        g_desktopImage = Image{};
    }
    if (g_followed < 0 || g_followed >= static_cast<int32_t>(g_session.streams.size()))
    {
        return std::nullopt;
    }
    g_lastGrab = std::chrono::steady_clock::now();
    const Portal::Stream &stream = g_session.streams[static_cast<std::size_t>(g_followed)];
    PipeWire::StreamFrame got;
    std::string error;
    if (!g_streams.nextFrame(stream.nodeId, g_followedSequence, static_cast<int32_t>(wait.count()), got, error))
    {
        if (!error.empty())
        {
            // The desktop's "stop sharing": released, and not asked for again
            // until the learner acts (spec 032 T021).
            release(DBus::Connection::session());
            g_followed = -1;
            g_state = ServiceState::Refused;
            g_ask.refused();
            fail(Refusal::withCode(Refusal::ScreenRevoked, "the desktop stopped sharing the screen (" + error + ")"));
        }
        return std::nullopt;
    }
    g_followedSequence = got.sequence;
    g_hadFrame = true;

    const Layout layout = currentLayout();
    const Rect monitor = stream.width > 0 && stream.height > 0 ? streamRect(stream)
                                                               : Rect{stream.x, stream.y, got.image.width, got.image.height};
    const Rect desktop = toDesktop(monitor, layout);
    ScreenStream::Frame frame;
    frame.sequence = ++g_outSequence;
    const int32_t imageWidth = got.image.width;
    const int32_t imageHeight = got.image.height;
    // How far a change in the stream's pixels reaches in desktop units: a
    // pixel of the stream is this many units wide, and the bilinear rule
    // looks one more stream pixel out.
    const int32_t reach = layout.scaled() ? static_cast<int32_t>(std::ceil(static_cast<double>(desktop.width) /
                                                                          std::max(imageWidth, 1))) +
                                                1
                                          : 1;
    // The same pixels grab() gives: one per desktop unit (G4). The desktop-sized
    // image is kept, and only what the compositor said changed is resampled
    // again: the whole-frame resample was most of the processor a still screen
    // cost.
    const bool geometryChanged = g_desktopImage.width != desktop.width || g_desktopImage.height != desktop.height ||
                                 g_nativeWidth != imageWidth || g_nativeHeight != imageHeight;
    const bool whole = !got.damageKnown || geometryChanged || g_desktopImage.empty();
    if (!layout.scaled())
    {
        g_desktopImage = std::move(got.image);
    }
    else
    {
        if (geometryChanged || g_desktopImage.empty())
        {
            g_desktopImage = Image{};
            g_desktopImage.width = desktop.width;
            g_desktopImage.height = desktop.height;
            g_desktopImage.stride = desktop.width * 4;
            g_desktopImage.pixels.resize(static_cast<std::size_t>(g_desktopImage.stride) *
                                         static_cast<std::size_t>(desktop.height));
        }
        if (whole)
        {
            resampleRegion(got.image, g_desktopImage, Rect{0, 0, desktop.width, desktop.height});
        }
    }
    g_nativeWidth = imageWidth;
    g_nativeHeight = imageHeight;
    g_desktopImage.originX = desktop.x;
    g_desktopImage.originY = desktop.y;
    g_desktopImage.scale = 1.0f;
    if (got.damageKnown)
    {
        std::vector<Rect> rects;
        for (const Rect &r : got.damage)
        {
            Rect d = toDesktop(mapImageToArea(r, monitor, imageWidth, imageHeight), layout);
            // The reach of the resampling each side: rounding must not
            // under-report (G2), and what was resampled must be what is reported.
            d.x -= reach;
            d.y -= reach;
            d.width += 2 * reach;
            d.height += 2 * reach;
            const int32_t x0 = std::max(d.x, desktop.x);
            const int32_t y0 = std::max(d.y, desktop.y);
            const int32_t x1 = std::min(d.x + d.width, desktop.x + desktop.width);
            const int32_t y1 = std::min(d.y + d.height, desktop.y + desktop.height);
            if (x1 > x0 && y1 > y0)
            {
                rects.push_back(Rect{x0, y0, x1 - x0, y1 - y0});
                if (layout.scaled() && !whole)
                {
                    resampleRegion(got.image, g_desktopImage, Rect{x0 - desktop.x, y0 - desktop.y, x1 - x0, y1 - y0});
                }
            }
        }
        frame.damage = std::move(rects);
    }
    frame.image = g_desktopImage;
    static bool saidPointer = false;
    static uint64_t framesSeen = 0;
    ++framesSeen;
    if (got.cursorKnown && !saidPointer)
    {
        saidPointer = true;
        LOG_INFO("[screen text] the stream reports the pointer (frame {})\n", framesSeen);
    }
    else if (!got.cursorKnown && !saidPointer && framesSeen == 60)
    {
        LOG_INFO("[screen text] no pointer position from the stream in the first 60 frames\n");
    }
    if (got.cursorKnown)
    {
        const Rect at = toDesktop(mapImageToArea(Rect{got.cursorX, got.cursorY, 1, 1}, monitor, imageWidth, imageHeight), layout);
        if (at.x >= desktop.x && at.x < desktop.x + desktop.width && at.y >= desktop.y && at.y < desktop.y + desktop.height)
        {
            frame.pointer = ScreenStream::Point{at.x, at.y};
        }
    }
    // Geometry and time only (FR-017); what LNX-W01 measures from the log.
    int64_t damaged = 0;
    for (const Rect &r : got.damage)
    {
        damaged += static_cast<int64_t>(r.width) * r.height;
    }
    LOG_DEBUG("[screen text] portal frame {}: damage {} ({} rects, {} of {} px), pointer {}\n", frame.sequence,
              got.damageKnown ? "reported" : "none", got.damage.size(), damaged,
              static_cast<int64_t>(imageWidth) * imageHeight, got.cursorKnown ? "on this screen" : "not on it");
    g_lastError.clear();
    return frame;
}

void streamStop()
{
    std::lock_guard lock(g_mutex);
    g_followed = -1;
    g_followedSequence = 0;
    g_desktopImage = Image{}; // nothing that held screen pixels stays (G6)
    release(DBus::Connection::session());
}

std::vector<Rect> streamMonitors()
{
    std::lock_guard lock(g_mutex);
    std::vector<Rect> out;
    if (!g_streams.isOpen())
    {
        return out;
    }
    const Layout layout = currentLayout();
    for (const Portal::Stream &stream : g_session.streams)
    {
        if (stream.width > 0 && stream.height > 0)
        {
            out.push_back(toDesktop(streamRect(stream), layout));
        }
    }
    return out;
}

void learnerAsked()
{
    std::lock_guard lock(g_mutex);
    if (!g_ask.mayAsk())
    {
        LOG_INFO("ScreenCapture (portal): the learner asked again; the sharing dialog may be shown\n");
    }
    g_ask.learnerAsked();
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
