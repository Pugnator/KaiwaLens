/// @file overlay.hh
/// @brief Windows that sit over other applications: the popups, the card,
/// the capture overlay, the watch strip (spec 026 R3).
#pragma once

#include "kaiwa/platform/capture.hh"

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

/// No taskbar button for @p window: the tray icon stands for the
/// application. Unlike Style::toolWindow it keeps its frame and its Alt+Tab
/// entry - the capture overlay, which Settings and the dictionary draw in.
/// Call before the window is first shown.
void keepOffTaskbar(GLFWwindow *window);

/// Turn "never takes focus" on or off for a window already shown.
void setNoActivate(GLFWwindow *window, bool on);

/// Configure capture exclusion; false restores normal recording visibility.
/// Returns whether the requested policy was applied. If exclusion fails, hide while grabbing.
bool excludeFromCapture(GLFWwindow *window, bool exclude = true);

/// Clicks inside @p rects (window pixels) reach @p window; everywhere else
/// they pass through to what is below. Empty: all of it passes through.
/// Cheap to call every frame: nothing is sent to the system unless the
/// rectangles changed.
void setInputRegion(GLFWwindow *window, const std::vector<Rect> &rects);

/// Once per frame for a window with an input region, on systems that must
/// follow the pointer to honour it (Windows); a no-op elsewhere.
void updateInputRegion(GLFWwindow *window);

/// Topmost again, without activating it: a window raised meanwhile can
/// have gone above it.
void raise(GLFWwindow *window);

/// raise(), and shown if it was hidden - still without taking focus.
void show(GLFWwindow *window);

/// Out of sight, off the taskbar; the application keeps running.
void hide(GLFWwindow *window);

/// @p window holds the keyboard focus now.
bool isForeground(GLFWwindow *window);

/// Whether the system frames @p window: a title bar, and a border that
/// resizes it - what GLFW's DECORATED and RESIZABLE become. Read back from
/// the window rather than from GLFW's own record, which the style changes
/// made here bypass. The word card's window must keep both (the interface
/// test the_native_window_owns_move_and_resize), which it used to check
/// through Windows' own API from the test host (sweep 2026-09-30, F13).
bool framed(GLFWwindow *window);

} // namespace Kaiwa::Platform::Overlay
