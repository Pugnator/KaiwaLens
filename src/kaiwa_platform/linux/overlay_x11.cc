/// @file overlay_x11.cc
/// @brief Windows over other applications on X11 (spec 026 T060, research
/// R3): the popups, the card, the watch strip.
///
/// - Above others: _NET_WM_STATE_ABOVE. Kept out of the taskbar and the
///   pager: _NET_WM_STATE_SKIP_TASKBAR/_PAGER and the UTILITY window type.
/// - Never taking focus: WM_HINTS.input = False and _NET_WM_USER_TIME = 0,
///   the two things window managers read before focusing a new window.
/// - Clicks between popups reach the window below: an XShape input region,
///   sent only when it changed (InputRegion). Windows flips a style bit
///   against the pointer every frame for the same effect; X11 has the real
///   thing.
///
/// Window-manager hints go in as properties while a window is unmapped, and
/// as EWMH client messages once it is shown. Without GLFW on X11 - Kotoba
/// Battle on a Wayland session with no XWayland - it does what GLFW alone
/// can, as overlay_glfw.cc used to.

#include "kaiwa/platform/input_region.hh"
#include "kaiwa/platform/overlay.hh"
#include "kaiwa/platform/platform.hh"
#include "linux_internal.hh"
#include "x11_internal.hh"

#include <cstdint>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>

#include <unordered_map>

namespace Kaiwa::Platform
{

namespace
{
std::unordered_map<::Window, InputRegion> g_regions;

bool isMapped(::Display *display, ::Window window)
{
    XWindowAttributes attributes{};
    return XGetWindowAttributes(display, window, &attributes) != 0 && attributes.map_state != IsUnmapped;
}

/// Whether @p window has @p state (an _NET_WM_STATE_* atom).
bool hasNetWmState(::Display *display, ::Window window, const char *state)
{
    const Atom value = X11::atom(display, state);
    Atom *states = nullptr;
    Atom type = None;
    int32_t format = 0;
    unsigned long count = 0;
    unsigned long after = 0;
    bool found = false;
    if (XGetWindowProperty(display, window, X11::atom(display, "_NET_WM_STATE"), 0, 64, False, XA_ATOM, &type, &format,
                           &count, &after, reinterpret_cast<uint8_t **>(&states)) == Success &&
        states != nullptr)
    {
        for (std::size_t i = 0; i < count && !found; ++i)
        {
            found = states[i] == value;
        }
        XFree(states);
    }
    return found;
}

/// Add or remove @p state (an _NET_WM_STATE_* atom) on @p window.
void netWmState(::Display *display, ::Window window, bool add, const char *state)
{
    const Atom netWmState = X11::atom(display, "_NET_WM_STATE");
    const Atom value = X11::atom(display, state);
    if (isMapped(display, window))
    {
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.window = window;
        event.xclient.message_type = netWmState;
        event.xclient.format = 32;
        event.xclient.data.l[0] = add ? 1 : 0; // _NET_WM_STATE_ADD / _REMOVE
        event.xclient.data.l[1] = static_cast<long>(value);
        event.xclient.data.l[3] = 1; // from a normal application
        XSendEvent(display, DefaultRootWindow(display), False, SubstructureRedirectMask | SubstructureNotifyMask,
                   &event);
        return;
    }
    // Unmapped: the window manager reads the property when it maps it.
    Atom *states = nullptr;
    Atom type = None;
    int32_t format = 0;
    unsigned long count = 0;
    unsigned long after = 0;
    std::vector<Atom> kept;
    if (XGetWindowProperty(display, window, netWmState, 0, 64, False, XA_ATOM, &type, &format, &count, &after,
                           reinterpret_cast<uint8_t **>(&states)) == Success &&
        states != nullptr)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            if (states[i] != value)
            {
                kept.push_back(states[i]);
            }
        }
        XFree(states);
    }
    if (add)
    {
        kept.push_back(value);
    }
    XChangeProperty(display, window, netWmState, XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<const uint8_t *>(kept.data()), static_cast<int32_t>(kept.size()));
}

void setInputHint(::Display *display, ::Window window, bool takesFocus)
{
    XWMHints *hints = XGetWMHints(display, window);
    XWMHints fresh{};
    XWMHints *use = hints != nullptr ? hints : &fresh;
    use->flags |= InputHint;
    use->input = takesFocus ? True : False;
    XSetWMHints(display, window, use);
    if (hints != nullptr)
    {
        XFree(hints);
    }
    const Atom userTime = X11::atom(display, "_NET_WM_USER_TIME");
    if (takesFocus)
    {
        XDeleteProperty(display, window, userTime);
    }
    else
    {
        // 0: "do not focus this window when it is mapped" (EWMH).
        const long zero = 0;
        XChangeProperty(display, window, userTime, XA_CARDINAL, 32, PropModeReplace,
                        reinterpret_cast<const uint8_t *>(&zero), 1);
    }
}
} // namespace

namespace Overlay
{
void configure(GLFWwindow *window, const Style &style)
{
    if (window == nullptr)
    {
        return;
    }
    glfwSetWindowAttrib(window, GLFW_FOCUS_ON_SHOW, style.noActivate ? GLFW_FALSE : GLFW_TRUE);
    ::Display *display = X11::glfwDisplay();
    const ::Window xwindow = X11::windowOf(window);
    if (display == nullptr || xwindow == 0)
    {
        glfwSetWindowAttrib(window, GLFW_FLOATING, style.topmost ? GLFW_TRUE : GLFW_FALSE);
        return;
    }
    X11::ErrorTrap trap;
    netWmState(display, xwindow, style.topmost, "_NET_WM_STATE_ABOVE");
    if (style.toolWindow)
    {
        netWmState(display, xwindow, true, "_NET_WM_STATE_SKIP_TASKBAR");
        netWmState(display, xwindow, true, "_NET_WM_STATE_SKIP_PAGER");
        const Atom utility = X11::atom(display, "_NET_WM_WINDOW_TYPE_UTILITY");
        XChangeProperty(display, xwindow, X11::atom(display, "_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace,
                        reinterpret_cast<const uint8_t *>(&utility), 1);
    }
    setInputHint(display, xwindow, !style.noActivate);
    XFlush(display);
}

void keepOffTaskbar(GLFWwindow *window)
{
    ::Display *display = X11::glfwDisplay();
    if (window == nullptr || display == nullptr)
    {
        return;
    }
    X11::ErrorTrap trap;
    netWmState(display, X11::windowOf(window), true, "_NET_WM_STATE_SKIP_TASKBAR");
    XFlush(display);
}

void setNoActivate(GLFWwindow *window, bool on)
{
    if (window == nullptr)
    {
        return;
    }
    glfwSetWindowAttrib(window, GLFW_FOCUS_ON_SHOW, on ? GLFW_FALSE : GLFW_TRUE);
    if (::Display *display = X11::glfwDisplay(); display != nullptr)
    {
        X11::ErrorTrap trap;
        setInputHint(display, X11::windowOf(window), !on);
        XFlush(display);
    }
}

bool excludeFromCapture(GLFWwindow *, bool exclude)
{
    // X11 and portal streams provide no per-window exclusion here.
    return !exclude;
}

void setInputRegion(GLFWwindow *window, const std::vector<Rect> &rects)
{
    ::Display *display = X11::glfwDisplay();
    const ::Window xwindow = X11::windowOf(window);
    if (display == nullptr || xwindow == 0)
    {
        // GLFW alone: all of the window, or none of it.
        if (window != nullptr)
        {
            glfwSetWindowAttrib(window, GLFW_MOUSE_PASSTHROUGH, rects.empty() ? GLFW_TRUE : GLFW_FALSE);
        }
        return;
    }
    InputRegion &region = g_regions[xwindow];
    if (!region.set(rects))
    {
        return; // what the server has already
    }
    std::vector<XRectangle> shape;
    for (const ShortRect &r : region.toShortRects())
    {
        shape.push_back({r.x, r.y, r.width, r.height});
    }
    X11::ErrorTrap trap;
    // An empty list is an empty region: every click passes through.
    XShapeCombineRectangles(display, xwindow, ShapeInput, 0, 0, shape.data(), static_cast<int32_t>(shape.size()),
                            ShapeSet, Unsorted);
    XFlush(display);
}

void updateInputRegion(GLFWwindow *)
{
    // Nothing to follow: the server applies the shape itself.
}

void raise(GLFWwindow *window)
{
    ::Display *display = X11::glfwDisplay();
    const ::Window xwindow = X11::windowOf(window);
    if (display != nullptr && xwindow != 0)
    {
        X11::ErrorTrap trap;
        // Windows' HWND_TOPMOST: into the layer the popups are in, then to
        // its top - raised in the normal layer, the card stayed under them.
        // Asked for only when missing, as the card raises every frame.
        if (!hasNetWmState(display, xwindow, "_NET_WM_STATE_ABOVE"))
        {
            netWmState(display, xwindow, true, "_NET_WM_STATE_ABOVE");
        }
        // Stacking only; focus is not asked for.
        XRaiseWindow(display, xwindow);
        XFlush(display);
    }
}

void show(GLFWwindow *window)
{
    if (window == nullptr)
    {
        return;
    }
    glfwShowWindow(window);
    raise(window);
}

void hide(GLFWwindow *window)
{
    if (window != nullptr)
    {
        glfwHideWindow(window);
    }
}

bool isForeground(GLFWwindow *window)
{
    ::Display *display = X11::glfwDisplay();
    const ::Window xwindow = X11::windowOf(window);
    if (display == nullptr || xwindow == 0)
    {
        return window != nullptr && glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
    }
    // What the window manager says is active, which is what the learner sees.
    ::Window *active = nullptr;
    Atom type = None;
    int32_t format = 0;
    unsigned long count = 0;
    unsigned long after = 0;
    X11::ErrorTrap trap;
    bool ours = false;
    if (XGetWindowProperty(display, DefaultRootWindow(display), X11::atom(display, "_NET_ACTIVE_WINDOW"), 0, 1, False,
                           XA_WINDOW, &type, &format, &count, &after,
                           reinterpret_cast<uint8_t **>(&active)) == Success &&
        active != nullptr)
    {
        ours = count == 1 && *active == xwindow;
        XFree(active);
    }
    else
    {
        ours = glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
    }
    return ours;
}

bool framed(GLFWwindow *window)
{
    ::Display *display = X11::glfwDisplay();
    const ::Window xwindow = X11::windowOf(window);
    if (display == nullptr || xwindow == 0)
    {
        return window != nullptr && glfwGetWindowAttrib(window, GLFW_DECORATED) == GLFW_TRUE &&
               glfwGetWindowAttrib(window, GLFW_RESIZABLE) == GLFW_TRUE;
    }
    X11::ErrorTrap trap;
    // A title bar: the window manager draws one unless _MOTIF_WM_HINTS says
    // decorations are set (flags bit 1) and none (decorations 0), which is
    // how GLFW writes an undecorated window.
    bool decorated = true;
    unsigned long *motif = nullptr;
    Atom type = None;
    int32_t format = 0;
    unsigned long count = 0;
    unsigned long after = 0;
    if (XGetWindowProperty(display, xwindow, X11::atom(display, "_MOTIF_WM_HINTS"), 0, 5, False, AnyPropertyType, &type,
                           &format, &count, &after, reinterpret_cast<uint8_t **>(&motif)) == Success &&
        motif != nullptr)
    {
        decorated = !(count >= 3 && (motif[0] & 2UL) != 0 && motif[2] == 0);
        XFree(motif);
    }
    // A border that resizes: not when the size hints pin the minimum and the
    // maximum to one size, which is how GLFW writes a fixed-size window.
    bool resizable = true;
    XSizeHints hints{};
    long supplied = 0;
    if (XGetWMNormalHints(display, xwindow, &hints, &supplied) != 0 && (hints.flags & PMinSize) != 0 &&
        (hints.flags & PMaxSize) != 0 && hints.min_width == hints.max_width && hints.min_height == hints.max_height)
    {
        resizable = false;
    }
    return decorated && resizable;
}
} // namespace Overlay

ServiceChoice Linux::overlayChoice()
{
    if (session().session == SessionType::Wayland && session().xwayland)
    {
        return {"Overlay", "x11-shape", ServiceState::Ready, "through XWayland"};
    }
    if (session().session == SessionType::X11)
    {
        return {"Overlay", "x11-shape", ServiceState::Ready, {}};
    }
    return {"Overlay", "glfw", ServiceState::Unavailable, "no X11: a window is click-through as a whole or not at all"};
}

} // namespace Kaiwa::Platform
