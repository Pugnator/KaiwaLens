/// @file display_win32.cc
/// @brief Monitors and the pointer on Windows - moved from kaiwa_app's
/// window.cc (getMonitorAtCursor), spec 023's tour and word_info_window.cc
/// (spec 026 T017).

#include "kaiwa/platform/display.hh"
#include "win32_internal.hh"

#include <cstdint>
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

namespace Kaiwa::Platform::Display
{

std::optional<std::pair<int32_t, int32_t>> pointer()
{
    POINT pt{};
    if (!GetCursorPos(&pt))
    {
        return std::nullopt;
    }
    return std::make_pair(static_cast<int32_t>(pt.x), static_cast<int32_t>(pt.y));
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
    const int32_t monX = mi.rcMonitor.left;
    const int32_t monY = mi.rcMonitor.top;

    int32_t count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    for (int32_t i = 0; i < count; ++i)
    {
        int32_t mx = 0;
        int32_t my = 0;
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

std::pair<int32_t, int32_t> clientToDesktop(GLFWwindow *window, int32_t x, int32_t y)
{
    POINT pt{x, y};
    if (window != nullptr)
    {
        // The process is per-monitor DPI aware (GLFW makes it so), so the
        // client's pixels and the desktop's are the same pixels: one
        // conversion, no scaling.
        ClientToScreen(glfwGetWin32Window(window), &pt);
    }
    return {static_cast<int32_t>(pt.x), static_cast<int32_t>(pt.y)};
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

bool escapeDown()
{
    return (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
}

std::optional<bool> modifierHeld(Modifier m)
{
    int32_t key = VK_SHIFT;
    switch (m)
    {
    case Modifier::Shift:
        key = VK_SHIFT;
        break;
    case Modifier::Ctrl:
        key = VK_CONTROL;
        break;
    case Modifier::Alt:
        key = VK_MENU;
        break;
    case Modifier::Super:
        // Either Windows key.
        return (GetAsyncKeyState(VK_LWIN) & 0x8000) != 0 || (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0;
    }
    return (GetAsyncKeyState(key) & 0x8000) != 0;
}

bool maskModifierRelease(Modifier m)
{
    if (m != Modifier::Alt && m != Modifier::Super)
    {
        return false; // a bare Shift or Ctrl opens nothing
    }
    HWND foreground = GetForegroundWindow();
    DWORD process = 0;
    if (foreground == nullptr || GetWindowThreadProcessId(foreground, &process) == 0 ||
        process == GetCurrentProcessId())
    {
        return false; // nothing to protect, or KaiwaLens's own window: never ours to type into
    }
    // 0xE8 is unassigned: no application acts on it, and its presence turns
    // the modifier's release into the end of a combination (the menu mask key
    // technique). Down and up, nothing else.
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = 0xE8;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = 0xE8;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(2, inputs, sizeof(INPUT)) == 2;
}

bool otherInputDown()
{
    // Virtual keys 1-254; the first few are the mouse buttons.
    for (int32_t key = 1; key < 255; ++key)
    {
        if (key != VK_ESCAPE && (GetAsyncKeyState(key) & 0x8000) != 0)
        {
            return true;
        }
    }
    return false;
}

} // namespace Kaiwa::Platform::Display
