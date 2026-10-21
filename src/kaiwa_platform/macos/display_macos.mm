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

#include <cstdint>
#include <GLFW/glfw3.h>

#include <cmath>

namespace Kaiwa::Platform
{

namespace Display
{
std::optional<std::pair<int32_t, int32_t>> pointer()
{
    NSScreen *primary = NSScreen.screens.firstObject;
    if (primary == nil)
    {
        return std::nullopt;
    }
    const NSPoint at = NSEvent.mouseLocation;
    const double top = NSMaxY(primary.frame);
    return std::make_pair(static_cast<int32_t>(std::floor(at.x)), static_cast<int32_t>(std::floor(top - at.y)));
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

float scale(GLFWmonitor *)
{
    // Physical per desktop unit, as the other systems mean it: on Windows a
    // desktop unit is a pixel and 150% is 1.5. On macOS a desktop unit is a
    // point, already scaled by the system, so layout needs no factor at all;
    // a Retina display's 2x belongs to the framebuffer, which the windows
    // hand ImGui as DisplayFramebufferScale. GLFW's content scale (2.0) here
    // doubled the practice page and the tour (2026-09-30).
    return 1.0f;
}

std::pair<int32_t, int32_t> clientToDesktop(GLFWwindow *window, int32_t x, int32_t y)
{
    int32_t wx = 0;
    int32_t wy = 0;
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
    return (NSEvent.pressedMouseButtons & 1U) != 0;
}

bool escapeDown()
{
    return false; // reading the keyboard of other programs needs a permission here
}

bool otherInputDown()
{
    return false; // the same permission
}

bool maskModifierRelease(Modifier)
{
    return false; // a bare Option or Command opens no menu
}

std::optional<bool> modifierHeld(Modifier m)
{
    // The class property reads the hardware state wherever the focus is, and
    // needs neither Accessibility nor Input Monitoring (findings-macos.md,
    // MAC-02, 2026-10-20).
    const NSEventModifierFlags flags = [NSEvent modifierFlags];
    switch (m)
    {
    case Modifier::Shift:
        return (flags & NSEventModifierFlagShift) != 0;
    case Modifier::Ctrl:
        return (flags & NSEventModifierFlagControl) != 0;
    case Modifier::Alt:
        return (flags & NSEventModifierFlagOption) != 0;
    case Modifier::Super:
        return (flags & NSEventModifierFlagCommand) != 0;
    }
    return std::nullopt;
}
} // namespace Display

ServiceChoice MacOS::displayChoice()
{
    return {"Display", "appkit", ServiceState::Ready, {}};
}

} // namespace Kaiwa::Platform
