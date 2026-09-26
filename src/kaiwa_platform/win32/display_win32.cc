/// @file display_win32.cc
/// @brief Monitors and the pointer on Windows - moved from kaiwa_app's
/// window.cc (getMonitorAtCursor), tour_anchors.cc and word_info_window.cc
/// (spec 026 T017).

#include "kaiwa/platform/display.hpp"
#include "win32_internal.hpp"

#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

namespace Kaiwa::Platform::Display
{

std::optional<std::pair<int, int>> pointer()
{
    POINT pt{};
    if (!GetCursorPos(&pt))
    {
        return std::nullopt;
    }
    return std::make_pair(static_cast<int>(pt.x), static_cast<int>(pt.y));
}

GLFWmonitor *monitorAtPointer()
{
    // Windows says which monitor holds the pointer; GLFW's monitor is found
    // by its origin.
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfo(hMon, &mi);
    const int monX = mi.rcMonitor.left;
    const int monY = mi.rcMonitor.top;

    int count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i)
    {
        int mx = 0;
        int my = 0;
        glfwGetMonitorPos(monitors[i], &mx, &my);
        if (mx == monX && my == monY)
        {
            return monitors[i];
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
    POINT pt{x, y};
    if (window != nullptr)
    {
        // The process is per-monitor DPI aware (GLFW makes it so), so the
        // client's pixels and the desktop's are the same pixels: one
        // conversion, no scaling.
        ClientToScreen(glfwGetWin32Window(window), &pt);
    }
    return {static_cast<int>(pt.x), static_cast<int>(pt.y)};
}

Rect windowRect(GLFWwindow *window)
{
    RECT r{};
    if (window == nullptr || !GetWindowRect(glfwGetWin32Window(window), &r))
    {
        return {};
    }
    return Rect{r.left, r.top, r.right - r.left, r.bottom - r.top};
}

bool isVisible(GLFWwindow *window)
{
    return window != nullptr && IsWindowVisible(glfwGetWin32Window(window)) != FALSE;
}

bool primaryButtonDown()
{
    return (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
}

} // namespace Kaiwa::Platform::Display
