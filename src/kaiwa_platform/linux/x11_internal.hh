/// @file x11_internal.hh
/// @brief What the X11 services share (spec 026 US3): GLFW's X connection
/// and windows, atoms, and the one Xlib error handler a process can have.
#pragma once

#include <cstdint>
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>

#include <string>

namespace Kaiwa::Platform::X11
{

/// GLFW's connection when GLFW runs on X11 (on a Wayland session that is
/// XWayland), else nullptr: the services then fall back to what GLFW alone
/// does.
::Display *glfwDisplay();

/// @p window's X window, or 0.
::Window windowOf(GLFWwindow *window);

/// An atom by name on @p display, created if missing.
Atom atom(::Display *display, const char *name);

/// Xlib has one error handler per process, and its default ends the process.
/// This one is installed once; it records the last error of each request
/// made inside an ErrorTrap on the calling thread, and logs any other.
class ErrorTrap
{
  public:
    ErrorTrap();
    ~ErrorTrap();
    ErrorTrap(const ErrorTrap &) = delete;
    ErrorTrap &operator=(const ErrorTrap &) = delete;

    /// XSync @p display and report whether an error arrived since the trap
    /// was set; its code in @p code.
    bool failed(::Display *display, int32_t *code = nullptr);
    /// The error's text, for the log.
    static std::string describe(::Display *display, int32_t code);
};

} // namespace Kaiwa::Platform::X11
