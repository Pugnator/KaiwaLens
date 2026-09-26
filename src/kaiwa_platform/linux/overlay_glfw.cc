/// @file overlay_glfw.cc
/// @brief Windows over other applications on Linux, as far as GLFW alone
/// goes (spec 026 T028) - until x11_overlay.cc (T060) sets the stacking,
/// type and focus hints and the click-through regions.
///
/// What GLFW does is real: "above" through _NET_WM_STATE_ABOVE, no focus
/// on show, and pass-through of the whole window (an empty XShape input
/// region). What it cannot do is let clicks through BETWEEN popups: with
/// any rectangle to keep, the whole window takes the clicks. The service
/// reports itself unavailable for that reason.

#include "kaiwa/platform/overlay.hpp"
#include "linux_internal.hpp"

#include <GLFW/glfw3.h>

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "stacking hints and click-through between popups arrive with spec 026 US3 (T060); "
                                "until then a window is click-through as a whole or not at all";
}

namespace Overlay
{
void configure(GLFWwindow *window, const Style &style)
{
    if (window == nullptr)
    {
        return;
    }
    glfwSetWindowAttrib(window, GLFW_FLOATING, style.topmost ? GLFW_TRUE : GLFW_FALSE);
    glfwSetWindowAttrib(window, GLFW_FOCUS_ON_SHOW, style.noActivate ? GLFW_FALSE : GLFW_TRUE);
}

void setNoActivate(GLFWwindow *window, bool on)
{
    if (window != nullptr)
    {
        glfwSetWindowAttrib(window, GLFW_FOCUS_ON_SHOW, on ? GLFW_FALSE : GLFW_TRUE);
    }
}

void setInputRegion(GLFWwindow *window, const std::vector<Rect> &rects)
{
    if (window == nullptr)
    {
        return;
    }
    const int passThrough = rects.empty() ? GLFW_TRUE : GLFW_FALSE;
    if (glfwGetWindowAttrib(window, GLFW_MOUSE_PASSTHROUGH) != passThrough)
    {
        glfwSetWindowAttrib(window, GLFW_MOUSE_PASSTHROUGH, passThrough);
    }
}

void updateInputRegion(GLFWwindow *)
{
    // Nothing follows the pointer here: the region is the window's own.
}

void raise(GLFWwindow *)
{
    // GLFW raises only by focusing, which the popups must never do; a
    // floating window stays above without it.
}

void show(GLFWwindow *window)
{
    if (window != nullptr)
    {
        glfwShowWindow(window);
    }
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
    return window != nullptr && glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
}
} // namespace Overlay

ServiceChoice Linux::overlayChoice()
{
    return {"Overlay", "glfw", ServiceState::Unavailable, kReason};
}

} // namespace Kaiwa::Platform
