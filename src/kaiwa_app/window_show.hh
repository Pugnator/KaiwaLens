/// @file window_show.hh
/// @brief Bringing a hidden KaiwaLens window back, on every system.
#pragma once

#include <GLFW/glfw3.h>
#include "kaiwa/platform/overlay.hh"

/// Restore @p window and make sure it is shown.
///
/// On Windows glfwRestoreWindow is SW_RESTORE, which also shows a hidden
/// window, and every screen relied on that. GLFW's X11 restore only
/// de-iconifies: a window that was hidden stayed hidden, and on Linux the
/// capture overlay, Settings and every other screen never appeared (found
/// on a nested X11 desktop, spec 026 US3). Showing it only when the restore
/// did not leaves Windows exactly as it was.
///
/// Nor does the X11 restore un-maximize a hidden window: it asks the window
/// manager, which answers only for mapped windows. The monitor-sized capture
/// overlay is one a window manager may maximize (xfwm4 does), and the word
/// card then opened over the whole screen. So once shown, restored again.
inline void restoreAndShow(GLFWwindow *window)
{
    glfwRestoreWindow(window);
    if (glfwGetWindowAttrib(window, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwShowWindow(window);
        if (glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE)
        {
            glfwRestoreWindow(window);
        }
    }
}

/// Receive selection drags while the source application keeps its keyboard.
inline void showSelectionWindow(GLFWwindow *window)
{
    Kaiwa::Platform::Overlay::setNoActivate(window, true);
    glfwSetWindowAttrib(window, GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    glfwSetWindowAttrib(window, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    Kaiwa::Platform::Overlay::show(window);
}
