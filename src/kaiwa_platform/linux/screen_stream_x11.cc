/// @file screen_stream_x11.cc
/// @brief The screen as a stream of changes on Linux (spec 067, tasks T041
/// and T043). On X11: XDamage on the root window says which rectangles
/// changed, and one SHM segment is read over those rectangles only (R1).
/// A Wayland session goes to the portal's stream (portal_screencast.cc).
///
/// A connection of its own, under a lock, as x11_capture.cc keeps: GLFW's
/// belongs to the main thread. libXdamage and libXrandr are opened at run
/// time (their -dev packages are not needed to build, nor the libraries to
/// run: the stream then says Unavailable).

#include "kaiwa/platform/screen_stream.hh"

#include "kaiwa/platform/platform.hh"
#include "linux_internal.hh"
#include "portal_screencast.hh"
#include "x11_internal.hh"

#include "logger/log.hpp"

#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xrandr.h>
#include <dlfcn.h>
#include <poll.h>
#include <sys/ipc.h>
#include <sys/shm.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace Kaiwa::Platform
{

namespace
{
// XDamage, declared here: the extension's header is not always installed.
using DamageId = XID;
constexpr int32_t DamageReportRawRectangles = 0;
constexpr int32_t DamageNotifyOffset = 0;

struct DamageNotifyEvent
{
    int type;
    unsigned long serial;
    Bool send_event;
    ::Display *display;
    Drawable drawable;
    DamageId damage;
    int level;
    Bool more;
    Time timestamp;
    XRectangle area;
    XRectangle geometry;
};

struct Libraries
{
    bool tried = false;
    bool ok = false;
    Bool (*damageQuery)(::Display *, int *, int *) = nullptr;
    DamageId (*damageCreate)(::Display *, Drawable, int) = nullptr;
    void (*damageSubtract)(::Display *, DamageId, XID, XID) = nullptr;
    void (*damageDestroy)(::Display *, DamageId) = nullptr;
    XRRMonitorInfo *(*getMonitors)(::Display *, Window, Bool, int *) = nullptr;
    void (*freeMonitors)(XRRMonitorInfo *) = nullptr;
};

/// Everything below is touched under g_mutex.
std::mutex g_mutex;
Libraries g_lib;
::Display *g_display = nullptr;
DamageId g_damage = 0;
int32_t g_damageEvent = 0;
std::string g_lastError;

Rect g_monitor;
bool g_following = false;
bool g_first = false; ///< the whole monitor is owed once, as the first frame
uint64_t g_sequence = 0;
std::vector<Rect> g_pending;
Image g_image; ///< the monitor, kept current

XShmSegmentInfo g_segment{};
bool g_segmentOk = false;

constexpr std::size_t MaxRects = 64;

/// The owner switched Auto Text Tracking off on Linux (2026-10-21): too slow
/// and too unlike Windows and macOS on GNOME Wayland. The stream below stays
/// for the day it is taken up again; flip this to bring it back.
constexpr bool kBlockedOnLinux = true;

bool loadLibraries()
{
    if (g_lib.tried)
    {
        return g_lib.ok;
    }
    g_lib.tried = true;
    void *damage = dlopen("libXdamage.so.1", RTLD_NOW | RTLD_LOCAL);
    void *randr = dlopen("libXrandr.so.2", RTLD_NOW | RTLD_LOCAL);
    if (damage == nullptr || randr == nullptr)
    {
        LOG_INFO("ScreenStream: libXdamage or libXrandr is not installed\n");
        return false;
    }
    g_lib.damageQuery = reinterpret_cast<decltype(g_lib.damageQuery)>(dlsym(damage, "XDamageQueryExtension"));
    g_lib.damageCreate = reinterpret_cast<decltype(g_lib.damageCreate)>(dlsym(damage, "XDamageCreate"));
    g_lib.damageSubtract = reinterpret_cast<decltype(g_lib.damageSubtract)>(dlsym(damage, "XDamageSubtract"));
    g_lib.damageDestroy = reinterpret_cast<decltype(g_lib.damageDestroy)>(dlsym(damage, "XDamageDestroy"));
    g_lib.getMonitors = reinterpret_cast<decltype(g_lib.getMonitors)>(dlsym(randr, "XRRGetMonitors"));
    g_lib.freeMonitors = reinterpret_cast<decltype(g_lib.freeMonitors)>(dlsym(randr, "XRRFreeMonitors"));
    g_lib.ok = g_lib.damageQuery && g_lib.damageCreate && g_lib.damageSubtract && g_lib.damageDestroy &&
               g_lib.getMonitors && g_lib.freeMonitors;
    return g_lib.ok;
}

bool fail(const std::string &why)
{
    LOG_ERROR("ScreenStream: {}\n", why);
    g_lastError = why;
    return false;
}

void releaseSegment()
{
    if (g_segmentOk)
    {
        if (g_display != nullptr)
        {
            XShmDetach(g_display, &g_segment);
            XSync(g_display, False);
        }
        shmdt(g_segment.shmaddr);
        g_segmentOk = false;
    }
    g_segment = XShmSegmentInfo{};
}

void closeAll()
{
    releaseSegment();
    g_image = Image{};
    g_pending.clear();
    g_following = false;
    if (g_display != nullptr)
    {
        if (g_damage != 0)
        {
            g_lib.damageDestroy(g_display, g_damage);
        }
        XCloseDisplay(g_display);
    }
    g_damage = 0;
    g_display = nullptr;
}

bool open()
{
    if (g_display != nullptr)
    {
        return true;
    }
    if (!loadLibraries())
    {
        return fail("The screen cannot be watched on this desktop.");
    }
    g_display = XOpenDisplay(nullptr);
    if (g_display == nullptr)
    {
        return fail("cannot connect to the X server");
    }
    int32_t major = 0;
    int32_t minor = 0;
    Bool pixmaps = False;
    int32_t errorBase = 0;
    if (!XShmQueryVersion(g_display, &major, &minor, &pixmaps) ||
        !g_lib.damageQuery(g_display, &g_damageEvent, &errorBase))
    {
        closeAll();
        return fail("The screen cannot be watched on this desktop.");
    }
    X11::ErrorTrap trap;
    g_damage = g_lib.damageCreate(g_display, DefaultRootWindow(g_display), DamageReportRawRectangles);
    if (trap.failed(g_display))
    {
        g_damage = 0;
        closeAll();
        return fail("The screen cannot be watched on this desktop.");
    }
    return true;
}

/// The monitor holding @p point, else the first.
bool monitorAt(ScreenStream::Point point, Rect &out)
{
    int32_t count = 0;
    XRRMonitorInfo *monitors = g_lib.getMonitors(g_display, DefaultRootWindow(g_display), True, &count);
    if (monitors == nullptr || count <= 0)
    {
        if (monitors != nullptr)
        {
            g_lib.freeMonitors(monitors);
        }
        return false;
    }
    int32_t chosen = 0;
    for (int32_t i = 0; i < count; ++i)
    {
        const XRRMonitorInfo &m = monitors[i];
        if (point.x >= m.x && point.x < m.x + m.width && point.y >= m.y && point.y < m.y + m.height)
        {
            chosen = i;
            break;
        }
    }
    out = Rect{monitors[chosen].x, monitors[chosen].y, monitors[chosen].width, monitors[chosen].height};
    g_lib.freeMonitors(monitors);
    return !out.empty();
}

/// One segment, as large as the monitor, that every read goes through.
bool makeSegment(const Rect &monitor)
{
    releaseSegment();
    const std::size_t bytes = static_cast<std::size_t>(monitor.width) * static_cast<std::size_t>(monitor.height) * 4;
    g_segment.shmid = shmget(IPC_PRIVATE, bytes, IPC_CREAT | 0600);
    if (g_segment.shmid < 0)
    {
        return false;
    }
    void *const mapped = shmat(g_segment.shmid, nullptr, 0);
    shmctl(g_segment.shmid, IPC_RMID, nullptr); // gone once detached
    if (reinterpret_cast<std::intptr_t>(mapped) == -1)
    {
        return false;
    }
    g_segment.shmaddr = static_cast<char *>(mapped);
    g_segment.readOnly = False;
    X11::ErrorTrap trap;
    if (!XShmAttach(g_display, &g_segment) || trap.failed(g_display))
    {
        shmdt(mapped);
        return false;
    }
    g_segmentOk = true;
    return true;
}

Rect clip(const Rect &r, const Rect &to)
{
    const int32_t x0 = std::max(r.x, to.x);
    const int32_t y0 = std::max(r.y, to.y);
    const int32_t x1 = std::min(r.x + r.width, to.x + to.width);
    const int32_t y1 = std::min(r.y + r.height, to.y + to.height);
    return x1 > x0 && y1 > y0 ? Rect{x0, y0, x1 - x0, y1 - y0} : Rect{};
}

Rect bounds(const std::vector<Rect> &rects)
{
    Rect b = rects.front();
    for (const Rect &r : rects)
    {
        const int32_t x1 = std::max(b.x + b.width, r.x + r.width);
        const int32_t y1 = std::max(b.y + b.height, r.y + r.height);
        b.x = std::min(b.x, r.x);
        b.y = std::min(b.y, r.y);
        b.width = x1 - b.x;
        b.height = y1 - b.y;
    }
    return b;
}

/// Reads @p area (desktop coordinates, inside the monitor) into g_image.
bool refresh(const Rect &area)
{
    const int32_t screen = DefaultScreen(g_display);
    XImage *ximage = XShmCreateImage(g_display, DefaultVisual(g_display, screen),
                                     static_cast<uint32_t>(DefaultDepth(g_display, screen)), ZPixmap, nullptr,
                                     &g_segment, static_cast<uint32_t>(area.width), static_cast<uint32_t>(area.height));
    if (ximage == nullptr)
    {
        return false;
    }
    if (ximage->bits_per_pixel != 32 || ximage->red_mask != 0xff0000 || ximage->green_mask != 0xff00 ||
        ximage->blue_mask != 0xff)
    {
        XDestroyImage(ximage);
        return fail("The screen cannot be watched on this desktop.");
    }
    ximage->data = g_segment.shmaddr;
    bool ok = false;
    {
        X11::ErrorTrap trap;
        ok = XShmGetImage(g_display, DefaultRootWindow(g_display), ximage, area.x, area.y, AllPlanes) &&
             !trap.failed(g_display);
    }
    if (ok)
    {
        for (int32_t row = 0; row < area.height; ++row)
        {
            const auto *from = reinterpret_cast<const uint8_t *>(ximage->data) +
                               static_cast<std::size_t>(row) * static_cast<std::size_t>(ximage->bytes_per_line);
            uint8_t *to =
                g_image.pixels.data() +
                static_cast<std::size_t>(area.y - g_monitor.y + row) * static_cast<std::size_t>(g_image.stride) +
                static_cast<std::size_t>(area.x - g_monitor.x) * 4;
            std::memcpy(to, from, static_cast<std::size_t>(area.width) * 4);
            for (int32_t x = 0; x < area.width; ++x)
            {
                to[x * 4 + 3] = 255; // the X channel is unused, not alpha
            }
        }
    }
    ximage->data = nullptr; // the segment stays
    XDestroyImage(ximage);
    return ok;
}

void addPending(const Rect &r)
{
    const Rect inside = clip(r, g_monitor);
    if (inside.empty())
    {
        return;
    }
    g_pending.push_back(inside);
    if (g_pending.size() > MaxRects)
    {
        g_pending = {bounds(g_pending)};
    }
}

/// Reads the damage events that arrived; true when any rectangle did.
void drain()
{
    bool any = false;
    while (XPending(g_display) > 0)
    {
        XEvent event;
        XNextEvent(g_display, &event);
        if (event.type == g_damageEvent + DamageNotifyOffset)
        {
            const auto &d = reinterpret_cast<const DamageNotifyEvent &>(event);
            addPending(Rect{d.area.x, d.area.y, d.area.width, d.area.height});
            any = true;
        }
    }
    if (any)
    {
        // Reset the server's damage so the next change is reported again.
        g_lib.damageSubtract(g_display, g_damage, None, None);
        XFlush(g_display);
    }
}
} // namespace

namespace ScreenStream
{
bool follow(Point point)
{
    if (kBlockedOnLinux)
    {
        return false;
    }
    if (session().session == SessionType::Wayland)
    {
        return PortalCapture::streamFollow(point);
    }
    if (session().session != SessionType::X11)
    {
        return false;
    }
    std::lock_guard lock(g_mutex);
    if (!open())
    {
        return false;
    }
    Rect monitor;
    if (!monitorAt(point, monitor))
    {
        return fail("no monitor was found");
    }
    if (g_following && monitor == g_monitor)
    {
        return true;
    }
    g_monitor = monitor;
    g_pending.clear();
    if (!makeSegment(monitor))
    {
        g_following = false;
        return fail("The screen cannot be watched on this desktop.");
    }
    g_image = Image{};
    g_image.width = monitor.width;
    g_image.height = monitor.height;
    g_image.stride = monitor.width * 4;
    g_image.originX = monitor.x;
    g_image.originY = monitor.y;
    g_image.scale = 1.0f; // as ScreenCapture::grab gives on X11 (G4)
    g_image.pixels.assign(static_cast<std::size_t>(g_image.stride) * static_cast<std::size_t>(monitor.height), 0);
    if (!refresh(monitor))
    {
        g_following = false;
        return fail("The screen cannot be watched on this desktop.");
    }
    g_first = true;
    g_following = true;
    g_lastError.clear();
    LOG_INFO("[screen text] x11 stream on {}x{} at {},{}\n", monitor.width, monitor.height, monitor.x, monitor.y);
    return true;
}

std::optional<Frame> next(uint64_t, std::chrono::milliseconds wait)
{
    if (session().session == SessionType::Wayland)
    {
        return PortalCapture::streamNext(0, wait);
    }
    std::lock_guard lock(g_mutex);
    if (!g_following)
    {
        return std::nullopt;
    }
    const auto until = std::chrono::steady_clock::now() + wait;
    for (;;)
    {
        drain();
        if (g_first || !g_pending.empty())
        {
            Frame frame;
            if (g_first)
            {
                g_first = false; // the whole monitor, with no report
            }
            else
            {
                std::vector<Rect> done;
                done.swap(g_pending);
                for (const Rect &r : done)
                {
                    if (!refresh(r))
                    {
                        fail("The screen cannot be watched on this desktop.");
                        return std::nullopt;
                    }
                }
                frame.damage = std::move(done);
            }
            frame.image = g_image;
            frame.sequence = ++g_sequence;
            return frame;
        }
        const auto left =
            std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now());
        if (left.count() <= 0)
        {
            return std::nullopt;
        }
        pollfd fd{ConnectionNumber(g_display), POLLIN, 0};
        poll(&fd, 1, static_cast<int>(left.count()));
    }
}

void stop()
{
    if (session().session == SessionType::Wayland)
    {
        PortalCapture::streamStop();
        return;
    }
    std::lock_guard lock(g_mutex);
    closeAll();
}

ServiceState state()
{
    if (session().session == SessionType::Wayland)
    {
        return PortalCapture::state();
    }
    if (session().session != SessionType::X11)
    {
        return ServiceState::Unavailable;
    }
    std::lock_guard lock(g_mutex);
    return loadLibraries() ? ServiceState::Ready : ServiceState::Unavailable;
}

std::string lastError()
{
    if (kBlockedOnLinux)
    {
        return "Auto Text Tracking is switched off on Linux for now.";
    }
    if (session().session == SessionType::Wayland)
    {
        return PortalCapture::lastError();
    }
    std::lock_guard lock(g_mutex);
    return g_lastError;
}

bool permitted()
{
    // X11 guards nothing; on Wayland the sharing dialog comes inside follow(),
    // as it does inside ScreenCapture::grab().
    return session().session == SessionType::X11 || session().session == SessionType::Wayland;
}

void askPermission()
{
    if (session().session == SessionType::Wayland)
    {
        PortalCapture::learnerAsked();
    }
}

std::vector<Rect> followableMonitors()
{
    if (session().session == SessionType::Wayland)
    {
        return PortalCapture::streamMonitors();
    }
    std::vector<Rect> out;
    if (session().session != SessionType::X11)
    {
        return out;
    }
    std::lock_guard lock(g_mutex);
    if (!open())
    {
        return out;
    }
    int32_t count = 0;
    XRRMonitorInfo *monitors = g_lib.getMonitors(g_display, DefaultRootWindow(g_display), True, &count);
    for (int32_t i = 0; monitors != nullptr && i < count; ++i)
    {
        out.push_back(Rect{monitors[i].x, monitors[i].y, monitors[i].width, monitors[i].height});
    }
    if (monitors != nullptr)
    {
        g_lib.freeMonitors(monitors);
    }
    return out;
}
} // namespace ScreenStream

} // namespace Kaiwa::Platform
