/// @file x11_common.cc
/// @brief GLFW's X connection, atoms and the error trap (spec 026 US3).

#include "x11_internal.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <mutex>

namespace Kaiwa::Platform::X11
{

namespace
{
std::once_flag g_handlerOnce;
thread_local int32_t t_trapDepth = 0;
thread_local int32_t t_lastError = 0;

int32_t onXError(::Display *display, XErrorEvent *event)
{
    if (t_trapDepth > 0)
    {
        t_lastError = event->error_code;
        return 0;
    }
    // Outside a trap the default handler would end the process over, say,
    // a window that closed a moment ago. Logged instead.
    char text[160] = {};
    XGetErrorText(display, event->error_code, text, sizeof text);
    LOG_INFO("X11: error {} ({}) on request {}.{}\n", static_cast<int32_t>(event->error_code), text,
             static_cast<int32_t>(event->request_code), static_cast<int32_t>(event->minor_code));
    return 0;
}
} // namespace

::Display *glfwDisplay()
{
    return glfwGetPlatform() == GLFW_PLATFORM_X11 ? glfwGetX11Display() : nullptr;
}

::Window windowOf(GLFWwindow *window)
{
    return window != nullptr && glfwGetPlatform() == GLFW_PLATFORM_X11 ? glfwGetX11Window(window) : 0;
}

Atom atom(::Display *display, const char *name)
{
    return XInternAtom(display, name, False);
}

ErrorTrap::ErrorTrap()
{
    // GLFW swaps its own handler in and out around a few calls and puts
    // back whatever it found, so installing this once keeps it installed.
    std::call_once(g_handlerOnce, [] { XSetErrorHandler(onXError); });
    if (t_trapDepth++ == 0)
    {
        t_lastError = 0;
    }
}

ErrorTrap::~ErrorTrap()
{
    --t_trapDepth;
}

bool ErrorTrap::failed(::Display *display, int32_t *code)
{
    XSync(display, False);
    if (code != nullptr)
    {
        *code = t_lastError;
    }
    return t_lastError != 0;
}

std::string ErrorTrap::describe(::Display *display, int32_t code)
{
    char text[160] = {};
    XGetErrorText(display, code, text, sizeof text);
    return text;
}

} // namespace Kaiwa::Platform::X11
