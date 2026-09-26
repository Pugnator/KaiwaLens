/// @file display_glfw.cc
/// @brief Monitors and windows on Linux through GLFW (spec 026 T028).
/// display_x11.cc (T062) adds the pointer.
///
/// GLFW knows where the pointer is only over our own windows, so until
/// T062 the pointer is "not known", which every caller already has an
/// answer for (the primary monitor; a size saved at once rather than on
/// the button's release).

#include "kaiwa/platform/display.hpp"
#include "linux_internal.hpp"

#include <GLFW/glfw3.h>

namespace Kaiwa::Platform
{

namespace Display
{
std::optional<std::pair<int, int>> pointer()
{
    return std::nullopt;
}

GLFWmonitor *monitorAtPointer()
{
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
    // Unknown outside our windows: "not down", so nothing waits for a
    // release that would never be seen.
    return false;
}
} // namespace Display

ServiceChoice Linux::displayChoice()
{
    return {"Display", "glfw", ServiceState::Ready, "the pointer outside our windows arrives with spec 026 US3 (T062)"};
}

} // namespace Kaiwa::Platform
