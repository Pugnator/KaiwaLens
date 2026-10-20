/**
 * @file host_window.hh
 * @brief A window of KaiwaLens's own beside the main one, drawn with ImGui
 *        (spec 026 T079-T081, research R9).
 *
 * The focus tour's dim and caption, the practice page and the capture toast
 * were native Windows windows painted with GDI, so they existed on Windows
 * only and the interface tests could not see them. Each is now one of these:
 * a GLFW window with its own OpenGL and ImGui contexts, drawn with the app's
 * fonts and theme, on every system - the technique the capture popups'
 * host already uses (popup_host_window.hh), which is left as it is.
 *
 * Two kinds:
 *   - an overlay: borderless, per-pixel alpha, topmost, never activated
 *     (a video in the background keeps its focus, spec 023 FR-004), off the
 *     taskbar. Optionally click-through outside the rectangles it is given.
 *   - an ordinary window: a title bar, in the taskbar, focusable - the
 *     practice page.
 *
 * Input is fed by hand, as the popup host does: the pointer wherever it is
 * on the screen (an overlay never has focus, so hover must not depend on
 * it) and the buttons from GLFW. No platform backend, so the main window's
 * callbacks never see these windows and these never see the main window's.
 */
#pragma once

#include "imgui.h"
#include "kaiwa/platform/capture.hh" // Kaiwa::Platform::Rect

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct GLFWwindow;
struct GLFWcursor;

namespace KaiwaUI
{

class HostWindow
{
  public:
    struct Options
    {
        /// The window's title, and its name in the log.
        const char *name = "KaiwaLens";
        /// A title bar, the taskbar, focus: the practice page. Otherwise an
        /// overlay.
        bool ordinary = false;
        /// An overlay that takes clicks only inside setInputRegion()'s
        /// rectangles; everywhere else they reach what is below.
        bool clickThrough = false;
    };

    explicit HostWindow(Options options);

    /// Idempotent. False when the window could not be made; the log says.
    bool create();

    /// Screen pixels.
    void place(int32_t x, int32_t y, int32_t width, int32_t height);

    /// An overlay: shown and topmost, without activating it. An ordinary
    /// window: shown, restored and brought forward.
    void show();
    void hide();
    bool visible() const;
    bool minimised() const;
    /// Topmost again, without activating; a window raised meanwhile can have
    /// gone above it.
    void raise();

    /// For a click-through overlay: where clicks reach it, in window pixels.
    void setInputRegion(const std::vector<Kaiwa::Platform::Rect> &rects);
    /// Once per frame for a click-through overlay, drawn or not: on Windows
    /// the region follows the pointer (overlay.hh).
    void followPointer();

    /// Call inside Begin: drag this native host by the ImGui title bar.
    void dragTitleBar();
    void setTitle(const std::string &title);
    /// The close box of an ordinary window was pressed since the last call.
    bool takeCloseRequest();

    /// The monitor scale the window is on: 1.0 at 100%.
    float scale() const;
    /// The bundled font: Latin and Japanese, any size (ImGui dynamic fonts).
    ImFont *font() const;
    GLFWwindow *window() const;

    /// Every host window that exists now (created and not destroyed), for the
    /// screen text cache to leave out of what it reads (spec 067 R6).
    static std::vector<HostWindow *> existing();

    /// Run @p fn with this window's ImGui context current - to measure text
    /// with its font outside a frame. Restores the caller's context.
    void withContext(const std::function<void()> &fn);

    /// One frame: cleared to @p clear, @p draw called between NewFrame and
    /// Render with this window's contexts current. The caller's ImGui and
    /// GL contexts are restored. Nothing happens while hidden. Optional capture
    /// receives this frame before swap as top-down premultiplied BGRA.
    void frame(const std::function<void()> &draw, const ImVec4 &clear, Kaiwa::Platform::Image *capture = nullptr);

    /// At exit, before GLFW goes.
    void destroy();

  private:
    static void onMouseButton(GLFWwindow *window, int32_t button, int32_t action, int32_t mods);
    static void onCursorPos(GLFWwindow *window, double x, double y);
    static void onCursorEnter(GLFWwindow *window, int32_t entered);

    Options m_options;
    GLFWwindow *m_window = nullptr;
    ImGuiContext *m_context = nullptr;
    ImFont *m_font = nullptr;
    GLFWcursor *m_hand = nullptr;
    GLFWcursor *m_arrow = nullptr;
    bool m_handShown = false; ///< the hand was the last cursor this window set
    bool m_visible = false;
    bool m_dragging = false;
    ImVec2 m_dragOffset;
    double m_lastFrame = 0.0;
    /// Button changes since the last frame, in order: a press and its release
    /// inside one frame are both seen.
    std::vector<bool> m_buttonEvents;
    /// The pointer as the window's own events place it, for a session where
    /// the platform cannot say where it is on the screen (Wayland, R4).
    bool m_pointerInside = false;
    double m_pointerX = 0.0;
    double m_pointerY = 0.0;
};

} // namespace KaiwaUI
