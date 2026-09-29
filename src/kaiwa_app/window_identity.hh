/// @file window_identity.hh
/// @brief KaiwaLens's name on a Linux desktop (spec 026 FR-019, T042), and
/// the one OpenGL context every window asks for (spec 028 T013).
#pragma once

#include <GLFW/glfw3.h>

/// The desktop entry's file name, Icon= and StartupWMClass=.
inline constexpr const char *kKaiwaDesktopId = "org.kaiwalens.KaiwaLens";

/// Name the window created next as KaiwaLens's, so the dock groups it under
/// the desktop entry: GLFW's X11 class and Wayland app id, ignored on
/// Windows. Call after glfwDefaultWindowHints, before glfwCreateWindow.
inline void hintKaiwaWindowIdentity()
{
    glfwWindowHintString(GLFW_X11_CLASS_NAME, kKaiwaDesktopId);
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, kKaiwaDesktopId);
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, kKaiwaDesktopId);
}

/// Ask for the context ImGui's `#version 330` needs: 3.3, core,
/// forward-compatible. macOS gives nothing else above 2.1, and a window that
/// asked for no version there got 2.1 and no shaders. The same everywhere,
/// so the four windows cannot drift apart again; the full-resolution
/// framebuffer on a Retina display. Call before glfwCreateWindow.
inline void applyContextHints()
{
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_COCOA_RETINA_FRAMEBUFFER, GLFW_TRUE);
}
