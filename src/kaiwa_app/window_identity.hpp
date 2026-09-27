/// @file window_identity.hpp
/// @brief KaiwaLens's name on a Linux desktop (spec 026 FR-019, T042).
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
