/// @file display_x11.cc
/// @brief Monitors, the pointer and our windows' geometry on Linux (spec
/// 026 T062, research R4).
///
/// The pointer: XQueryPointer on an X11 session, where the server knows it
/// wherever it is. On a Wayland session XWayland knows it only while it is
/// over an X window, so there it is "not known" - which every caller
/// already has an answer for (the primary monitor; a size saved at once).
/// Monitors and scale come from GLFW; geometry from GLFW too.

#include "kaiwa/platform/display.hpp"
#include "kaiwa/platform/platform.hpp"
#include "linux_internal.hpp"
#include "x11_internal.hpp"

namespace Kaiwa::Platform
{

namespace
{
/// The pointer and the button state, where the X server can tell.
bool queryPointer(int &x, int &y, unsigned &mask)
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
    int wx = 0;
    int wy = 0;
    X11::ErrorTrap trap;
    return XQueryPointer(display, DefaultRootWindow(display), &root, &child, &x, &y, &wx, &wy, &mask) != False;
}
} // namespace

namespace Display
{
std::optional<std::pair<int, int>> pointer()
{
    int x = 0;
    int y = 0;
    unsigned mask = 0;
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
        int count = 0;
        GLFWmonitor **monitors = glfwGetMonitors(&count);
        for (int i = 0; i < count; ++i)
        {
            int mx = 0;
            int my = 0;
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

std::pair<int, int> clientToDesktop(GLFWwindow *window, int x, int y)
{
    int wx = 0;
    int wy = 0;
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
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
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
    int x = 0;
    int y = 0;
    unsigned mask = 0;
    // Unknown (a Wayland session): "not down", so nothing waits for a
    // release that would never be seen.
    return queryPointer(x, y, mask) && (mask & Button1Mask) != 0;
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
