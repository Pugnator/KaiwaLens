/// @file display_macos.mm
/// @brief Monitors, the pointer and our windows' geometry on macOS (spec 028
/// T011, T034, research R9).
///
/// Desktop coordinates are GLFW's: points, from the top-left corner of the
/// primary display, y downwards. AppKit counts from the bottom-left, so the
/// pointer is turned over. Reading it needs no permission.

#include "kaiwa/platform/display.hh"
#include "macos_internal.hh"

#import <AppKit/AppKit.h>

#include <GLFW/glfw3.h>

#include <cmath>

namespace Kaiwa::Platform
{

namespace Display
{
std::optional<std::pair<int, int>> pointer()
{
    NSScreen *primary = NSScreen.screens.firstObject;
    if (primary == nil)
    {
        return std::nullopt;
    }
    const NSPoint at = NSEvent.mouseLocation;
    const double top = NSMaxY(primary.frame);
    return std::make_pair(static_cast<int>(std::floor(at.x)), static_cast<int>(std::floor(top - at.y)));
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
        // Points on both sides: a window's content position is the desktop's.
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
    return (NSEvent.pressedMouseButtons & 1U) != 0;
}
} // namespace Display

ServiceChoice MacOS::displayChoice()
{
    return {"Display", "appkit", ServiceState::Ready, {}};
}

} // namespace Kaiwa::Platform
