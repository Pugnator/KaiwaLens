/// @file overlay_macos.mm
/// @brief The overlay on macOS, until it floats (spec 028 T011): windows are
/// shown and hidden through GLFW, but nothing keeps them above other
/// applications or lets a click through. Replaced by the all-Spaces
/// NSWindow (T035).

#include "kaiwa/platform/overlay.hh"
#include "macos_internal.hh"

#include <GLFW/glfw3.h>

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "floating above other applications arrives on macOS with spec 028 T035";
}

namespace Overlay
{
void configure(GLFWwindow *, const Style &)
{
}

void setNoActivate(GLFWwindow *, bool)
{
}

void setInputRegion(GLFWwindow *, const std::vector<Rect> &)
{
}

void updateInputRegion(GLFWwindow *)
{
}

void raise(GLFWwindow *)
{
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

ServiceChoice MacOS::overlayChoice()
{
    return {"Overlay", "glfw", ServiceState::Unavailable, kReason};
}

} // namespace Kaiwa::Platform
