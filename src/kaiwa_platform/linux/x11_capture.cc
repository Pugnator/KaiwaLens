/// @file x11_capture.cc
/// @brief Reading the screen on X11 (spec 026 T059, research R5):
/// XShmGetImage of the root window, XGetImage where shared memory is not
/// offered (a remote display). Wayland sessions read the screen through
/// the ScreenCast portal instead (T073, portal_screencast.cc); XWayland's
/// root holds only X windows there. ScreenCapture's functions dispatch by
/// the session's type.
///
/// A connection of its own, under a lock: a capture may come from the
/// watch window's worker as well as the main thread, and GLFW's connection
/// belongs to the main thread.

#include "kaiwa/platform/capture.hh"
#include "kaiwa/platform/platform.hh"
#include "linux_internal.hh"
#include "portal_screencast.hh"
#include "x11_internal.hh"

#include "logger/log.hpp"

#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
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
std::mutex g_mutex;
::Display *g_display = nullptr;
bool g_shm = false;
std::string g_lastError;

Image fail(const std::string &why)
{
    LOG_ERROR("ScreenCapture: {}\n", why);
    g_lastError = why;
    return {};
}

/// The shift that brings @p mask's lowest bit to bit 0, and its width.
void maskShape(uint64_t mask, int32_t &shift, int32_t &bits)
{
    shift = 0;
    bits = 0;
    if (mask == 0)
    {
        return;
    }
    while ((mask & 1) == 0)
    {
        mask >>= 1;
        ++shift;
    }
    while ((mask & 1) != 0)
    {
        mask >>= 1;
        ++bits;
    }
}

std::uint8_t channel(uint64_t pixel, int32_t shift, int32_t bits)
{
    if (bits == 0)
    {
        return 0;
    }
    const uint64_t value = (pixel >> shift) & ((uint64_t{1} << bits) - 1);
    return static_cast<std::uint8_t>(bits >= 8 ? value >> (bits - 8) : value * 255 / ((uint64_t{1} << bits) - 1));
}

/// @p ximage as BGRA with an opaque alpha. The common layout - 32 bits,
/// little-endian, red in 0xff0000 - is copied row by row; anything else
/// goes through the masks a pixel at a time.
void toBgra(XImage *ximage, Image &image)
{
    image.width = ximage->width;
    image.height = ximage->height;
    image.stride = image.width * 4;
    image.pixels.resize(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(image.height));
    const bool fast = ximage->bits_per_pixel == 32 && ximage->byte_order == LSBFirst && ximage->red_mask == 0xff0000 &&
                      ximage->green_mask == 0x00ff00 && ximage->blue_mask == 0x0000ff;
    for (int32_t y = 0; y < image.height; ++y)
    {
        std::uint8_t *out = image.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride);
        if (fast)
        {
            std::memcpy(out,
                        ximage->data + static_cast<std::size_t>(y) * static_cast<std::size_t>(ximage->bytes_per_line),
                        static_cast<std::size_t>(image.stride));
            for (int32_t x = 0; x < image.width; ++x)
            {
                out[x * 4 + 3] = 255;
            }
            continue;
        }
        int32_t rs = 0, rb = 0, gs = 0, gb = 0, bs = 0, bb = 0;
        maskShape(ximage->red_mask, rs, rb);
        maskShape(ximage->green_mask, gs, gb);
        maskShape(ximage->blue_mask, bs, bb);
        for (int32_t x = 0; x < image.width; ++x)
        {
            const uint64_t pixel = XGetPixel(ximage, x, y);
            out[x * 4 + 0] = channel(pixel, bs, bb);
            out[x * 4 + 1] = channel(pixel, gs, gb);
            out[x * 4 + 2] = channel(pixel, rs, rb);
            out[x * 4 + 3] = 255;
        }
    }
}

/// XShmGetImage into a segment made for this capture; false (with nothing
/// read) when the server refused it.
bool grabShm(const Rect &area, Image &image)
{
    const int32_t screen = DefaultScreen(g_display);
    XShmSegmentInfo segment{};
    XImage *ximage = XShmCreateImage(g_display, DefaultVisual(g_display, screen),
                                     static_cast<uint32_t>(DefaultDepth(g_display, screen)), ZPixmap, nullptr, &segment,
                                     static_cast<uint32_t>(area.width), static_cast<uint32_t>(area.height));
    if (ximage == nullptr)
    {
        return false;
    }
    segment.shmid =
        shmget(IPC_PRIVATE, static_cast<std::size_t>(ximage->bytes_per_line) * static_cast<std::size_t>(ximage->height),
               IPC_CREAT | 0600);
    if (segment.shmid < 0)
    {
        XDestroyImage(ximage);
        return false;
    }
    void *const mapped = shmat(segment.shmid, nullptr, 0);
    // shmat's failure is (void *)-1: compared as an integer, so no pointer
    // is ever made from one.
    const bool mappedOk = reinterpret_cast<std::intptr_t>(mapped) != -1;
    segment.shmaddr = ximage->data = static_cast<char *>(mapped);
    segment.readOnly = False;
    bool ok = false;
    {
        X11::ErrorTrap trap;
        if (mappedOk && XShmAttach(g_display, &segment) && !trap.failed(g_display))
        {
            ok = XShmGetImage(g_display, DefaultRootWindow(g_display), ximage, area.x, area.y, AllPlanes) &&
                 !trap.failed(g_display);
            XShmDetach(g_display, &segment);
            XSync(g_display, False);
        }
    }
    if (ok)
    {
        toBgra(ximage, image);
    }
    if (mappedOk)
    {
        shmdt(segment.shmaddr);
    }
    shmctl(segment.shmid, IPC_RMID, nullptr);
    ximage->data = nullptr; // the segment, already released
    XDestroyImage(ximage);
    return ok;
}
} // namespace

namespace ScreenCapture
{
Image grab(const Rect &area)
{
    if (session().session == SessionType::Wayland)
    {
        return PortalCapture::grab(area);
    }
    std::lock_guard lock(g_mutex);
    const auto started = std::chrono::steady_clock::now();
    if (area.empty())
    {
        return fail("an empty area was asked for");
    }
    if (g_display == nullptr)
    {
        g_display = XOpenDisplay(nullptr);
        if (g_display == nullptr)
        {
            return fail("cannot connect to the X server");
        }
        int32_t major = 0;
        int32_t minor = 0;
        Bool pixmaps = False;
        g_shm = XShmQueryVersion(g_display, &major, &minor, &pixmaps) != False;
    }

    // Only what is on the screen: the root window's extent.
    XWindowAttributes root{};
    XGetWindowAttributes(g_display, DefaultRootWindow(g_display), &root);
    const int32_t x0 = std::max(area.x, 0);
    const int32_t y0 = std::max(area.y, 0);
    const int32_t x1 = std::min(area.x + area.width, root.width);
    const int32_t y1 = std::min(area.y + area.height, root.height);
    if (x1 <= x0 || y1 <= y0)
    {
        return fail("the area is off the screen");
    }
    const Rect onScreen{x0, y0, x1 - x0, y1 - y0};

    Image image;
    const char *how = "shm";
    if (!g_shm || !grabShm(onScreen, image))
    {
        how = "getimage";
        X11::ErrorTrap trap;
        XImage *ximage = XGetImage(g_display, DefaultRootWindow(g_display), onScreen.x, onScreen.y,
                                   static_cast<uint32_t>(onScreen.width), static_cast<uint32_t>(onScreen.height),
                                   AllPlanes, ZPixmap);
        if (ximage == nullptr || trap.failed(g_display))
        {
            if (ximage != nullptr)
            {
                XDestroyImage(ximage);
            }
            return fail("the X server refused to read the screen");
        }
        toBgra(ximage, image);
        XDestroyImage(ximage);
    }
    image.originX = onScreen.x;
    image.originY = onScreen.y;
    const auto ms =
        static_cast<double>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count()) /
        1000.0;
    LOG_DEBUG("ScreenCapture: {}x{} at {},{} in {:.1f} ms ({})\n", image.width, image.height, image.originX,
              image.originY, ms, how);
    g_lastError.clear();
    return image;
}

std::string lastError()
{
    if (session().session == SessionType::Wayland)
    {
        return PortalCapture::lastError();
    }
    std::lock_guard lock(g_mutex);
    return g_lastError;
}

ServiceState state()
{
    if (session().session == SessionType::Wayland)
    {
        return PortalCapture::state();
    }
    return session().session == SessionType::X11 ? ServiceState::Ready : ServiceState::Unavailable;
}

bool permitted()
{
    return true; // X11 guards nothing; the portal asks inside grab()
}

void askPermission()
{
    // The learner acted again after a refusal: on a portal desktop the
    // sharing dialog may be shown on the next grab (spec 032 T021).
    PortalCapture::learnerAsked();
}
} // namespace ScreenCapture

ServiceChoice Linux::captureChoice()
{
    if (session().session == SessionType::X11)
    {
        return {"ScreenCapture", "x11-shm", ServiceState::Ready, {}};
    }
    return PortalCapture::choice();
}

} // namespace Kaiwa::Platform
