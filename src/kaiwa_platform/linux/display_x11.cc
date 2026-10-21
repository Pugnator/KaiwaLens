/// @file display_x11.cc
/// @brief Monitors, the pointer and our windows' geometry on Linux (spec
/// 026 T062, research R4).
///
/// The pointer: XQueryPointer on an X11 session, where the server knows it
/// wherever it is. On a Wayland session XWayland knows it only while it is
/// over an X window, so there it is "not known" - which every caller
/// already has an answer for (the primary monitor; a size saved at once).
/// Monitors and scale come from GLFW; geometry from GLFW too.

#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/platform.hh"
#include "linux_internal.hh"
#include "x11_internal.hh"
#include <cstdint>

namespace Kaiwa::Platform
{

namespace
{
/// The pointer and the button state, where the X server can tell.
bool queryPointer(int32_t &x, int32_t &y, uint32_t &mask)
{
    if (session().session != SessionType::X11)
    {
        return false;
    }
    ::Display *display = X11::glfwDisplay();
    if (display == nullptr)
    {
        return false;
    }
    ::Window root = 0;
    ::Window child = 0;
    int32_t wx = 0;
    int32_t wy = 0;
    X11::ErrorTrap trap;
    return XQueryPointer(display, DefaultRootWindow(display), &root, &child, &x, &y, &wx, &wy, &mask) != False;
}
} // namespace

namespace Display
{
std::optional<std::pair<int32_t, int32_t>> pointer()
{
    int32_t x = 0;
    int32_t y = 0;
    uint32_t mask = 0;
    if (!queryPointer(x, y, mask))
    {
        return std::nullopt;
    }
    return std::make_pair(x, y);
}

GLFWmonitor *monitorAtPointer()
{
    if (const auto at = pointer())
    {
        int32_t count = 0;
        GLFWmonitor **monitors = glfwGetMonitors(&count);
        for (int32_t i = 0; i < count; ++i)
        {
            int32_t mx = 0;
            int32_t my = 0;
            glfwGetMonitorPos(monitors[i], &mx, &my);
            const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
            if (mode != nullptr && at->first >= mx && at->first < mx + mode->width && at->second >= my &&
                at->second < my + mode->height)
            {
                return monitors[i];
            }
        }
    }
    return glfwGetPrimaryMonitor();
}

float scale(GLFWmonitor *monitor)
{
    float x = 1.0f;
    float y = 1.0f;
    if (monitor != nullptr)
    {
        glfwGetMonitorContentScale(monitor, &x, &y);
    }
    return x;
}

std::pair<int32_t, int32_t> clientToDesktop(GLFWwindow *window, int32_t x, int32_t y)
{
    int32_t wx = 0;
    int32_t wy = 0;
    if (window != nullptr)
    {
        // X11 has one pixel space: a window's position and its client's
        // pixels are the desktop's.
        glfwGetWindowPos(window, &wx, &wy);
    }
    return {wx + x, wy + y};
}

Rect windowRect(GLFWwindow *window)
{
    if (window == nullptr)
    {
        return {};
    }
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = 0;
    int32_t bottom = 0;
    glfwGetWindowPos(window, &x, &y);
    glfwGetWindowSize(window, &width, &height);
    glfwGetWindowFrameSize(window, &left, &top, &right, &bottom);
    return Rect{x - left, y - top, width + left + right, height + top + bottom};
}

bool isVisible(GLFWwindow *window)
{
    return window != nullptr && glfwGetWindowAttrib(window, GLFW_VISIBLE) == GLFW_TRUE;
}

bool primaryButtonDown()
{
    int32_t x = 0;
    int32_t y = 0;
    uint32_t mask = 0;
    // Unknown (a Wayland session): "not down", so nothing waits for a
    // release that would never be seen.
    return queryPointer(x, y, mask) && (mask & Button1Mask) != 0;
}

bool escapeDown()
{
    return false; // the card's own window takes the key
}

bool otherInputDown()
{
    return false; // the keyboard of other programs is not ours to read
}

bool maskModifierRelease(Modifier)
{
    return false; // a bare Alt opens no menu on these desktops (research R3, to verify in T003)
}

std::optional<bool> modifierHeld(Modifier m)
{
    int32_t x = 0;
    int32_t y = 0;
    uint32_t mask = 0;
    if (!queryPointer(x, y, mask))
    {
        return std::nullopt; // a Wayland session: the server cannot tell
    }
    uint32_t bit = 0;
    switch (m)
    {
    case Modifier::Shift:
        bit = ShiftMask;
        break;
    case Modifier::Ctrl:
        bit = ControlMask;
        break;
    case Modifier::Alt:
        bit = Mod1Mask;
        break;
    case Modifier::Super:
        bit = Mod4Mask;
        break;
    }
    return (mask & bit) != 0;
}
} // namespace Display

ServiceChoice Linux::displayChoice()
{
    if (session().session == SessionType::X11)
    {
        return {"Display", "x11", ServiceState::Ready, {}};
    }
    return {"Display", "glfw", ServiceState::Ready,
            "the pointer is not known outside our windows on a Wayland session (research R4)"};
}

} // namespace Kaiwa::Platform
