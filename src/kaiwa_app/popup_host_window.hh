/**
 * @file popup_host_window.hh
 * @brief The one window the capture popups live in (spec 025, research R3).
 *
 * The application has one GLFW window, and it is the card's window as much
 * as the capture overlay's, so the popups cannot be ImGui windows inside
 * it: they would go wherever the card goes. They used to be RichEdit
 * windows of their own for exactly that reason. This is their replacement:
 * one borderless, topmost, per-pixel-alpha GLFW window with its own ImGui
 * context, covering the monitor the capture came from while popups exist,
 * transparent and click-through everywhere a popup is not.
 *
 * Click-through is per region, not per window. Windows has no per-region
 * click-through across processes: HTTRANSPARENT from WM_NCHITTEST passes a
 * click only to windows of the same thread. So the host is a layered
 * window whose WS_EX_TRANSPARENT bit follows the pointer each frame - set
 * while the pointer is outside the rectangles the popups publish, clear
 * while it is over one - and answers HTTRANSPARENT as well, for the frame
 * in between and for the card (the same thread's window).
 * It never activates (WS_EX_NOACTIVATE), as the RichEdit popups never did:
 * the card, when it opens, is the window that takes the keyboard.
 *
 * Its ImGui context has its own font atlas (the same font, the same size)
 * and its own OpenGL context; nothing is shared with the main window, so
 * nothing can be torn down under it. Input is fed by hand from the cursor
 * position and GLFW's button state - no platform backend, so the main
 * window's callbacks never see the host and the host never sees theirs.
 */
#pragma once

#include "imgui.h"

#include <cstdint>
#include <functional>
#include <vector>

struct GLFWwindow;

namespace KaiwaUI::PopupHost
{

/// The host's native window, or nullptr before it is made.
GLFWwindow *window();

/// A screen rectangle in pixels, inclusive-exclusive.
struct Rect
{
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = 0;
    int32_t bottom = 0;
};

/// Show the host covering @p area (screen pixels), creating it on first
/// use. Returns false if the window could not be made; the caller then has
/// no popups to show and says so in the log.
bool show(const Rect &area);

/// Hide it. The window and its context are kept for the next capture.
void hide();

bool visible();

/// The screen-space origin of the host's client area, for placing popups.
ImVec2 origin();

/// Where clicks land: outside these, the pointer falls through to whatever
/// is underneath. Published by the popups' draw each frame.
void setHitRects(std::vector<Rect> rects);

/// One frame in the host's ImGui context: @p draw is called between
/// NewFrame and Render with the host's context current. Restores the
/// caller's ImGui and GL contexts before returning. Does nothing while
/// hidden.
void frame(const std::function<void()> &draw);

/// Tears the window and its context down; at application exit.
void shutdown();

} // namespace KaiwaUI::PopupHost
