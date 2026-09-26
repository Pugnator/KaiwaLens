/// @file overlay.hpp
/// @brief Windows that sit over other applications: the popups, the card,
/// the capture overlay (spec 026 R3).
#pragma once

#include "kaiwa/platform/capture.hpp"

#include <vector>

struct GLFWwindow;

namespace Kaiwa::Platform::Overlay
{

struct Style
{
    bool topmost = true;     ///< above other applications' windows
    bool noActivate = false; ///< showing or clicking it does not take focus
    bool toolWindow = true;  ///< no taskbar or Alt+Tab entry
};

/// Apply @p style. Call before the window is first shown where possible:
/// some systems read these only when a window is mapped.
void configure(GLFWwindow *window, const Style &style);

/// Clicks inside @p rects (window pixels) reach @p window; everywhere else
/// they pass through to what is below. Empty: all of it passes through.
/// Cheap to call every frame: nothing is sent to the system unless the
/// rectangles changed.
void setInputRegion(GLFWwindow *window, const std::vector<Rect> &rects);

/// Once per frame for windows with an input region, on systems that need
/// to follow the pointer to honour it (Windows); a no-op elsewhere.
void updateInputRegion(GLFWwindow *window);

/// Show without taking focus when the style says noActivate.
void show(GLFWwindow *window);
void hide(GLFWwindow *window);

} // namespace Kaiwa::Platform::Overlay
