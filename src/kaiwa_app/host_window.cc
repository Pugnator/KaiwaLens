/**
 * @file host_window.cc
 * @brief A window of KaiwaLens's own beside the main one. See the header.
 */

#include "host_window.hh"

#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <cstdint>
#include <GLFW/glfw3.h>

#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/icon.hh"
#include "kaiwa/platform/overlay.hh"

#include "app_fonts.hh"
#include "logger/log.hpp"
#include "window_identity.hh"
#include "metrics/profiler.hh"

#include <algorithm>
#include <cfloat>
#include <mutex>

namespace KaiwaUI
{

namespace
{
std::mutex g_existingMutex;
std::vector<HostWindow *> g_existing;
} // namespace

std::vector<HostWindow *> HostWindow::existing()
{
    std::lock_guard<std::mutex> lock(g_existingMutex);
    return g_existing;
}

HostWindow::HostWindow(Options options) : m_options(options)
{
}

void HostWindow::onMouseButton(GLFWwindow *window, int32_t button, int32_t action, int32_t)
{
    auto *self = static_cast<HostWindow *>(glfwGetWindowUserPointer(window));
    if (self != nullptr && button == GLFW_MOUSE_BUTTON_LEFT)
    {
        self->m_buttonEvents.push_back(action == GLFW_PRESS);
    }
}

void HostWindow::onCursorPos(GLFWwindow *window, double x, double y)
{
    if (auto *self = static_cast<HostWindow *>(glfwGetWindowUserPointer(window)); self != nullptr)
    {
        self->m_pointerInside = true;
        self->m_pointerX = x;
        self->m_pointerY = y;
    }
}

void HostWindow::onCursorEnter(GLFWwindow *window, int32_t entered)
{
    if (auto *self = static_cast<HostWindow *>(glfwGetWindowUserPointer(window)); self != nullptr)
    {
        self->m_pointerInside = entered == GLFW_TRUE;
    }
}

bool HostWindow::create()
{
    RECORD_CALL();
    if (m_window != nullptr)
    {
        return true;
    }
    GLFWwindow *previousWindow = glfwGetCurrentContext();
    ImGuiContext *previousContext = ImGui::GetCurrentContext();

    // Hints apply to the window created next (popup_host_window.cc).
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    if (m_options.ordinary)
    {
        // Dragged onto a monitor with other scaling, it keeps its apparent
        // size, as the GDI page did on WM_DPICHANGED.
        glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    }
    else
    {
        glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
        glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
        glfwWindowHint(GLFW_FLOATING, GLFW_TRUE);
        glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
    }
    applyContextHints();
    hintKaiwaWindowIdentity();
    m_window = glfwCreateWindow(64, 64, m_options.name, nullptr, nullptr);
    glfwDefaultWindowHints();
    if (m_window == nullptr)
    {
        LOG_ERROR("{}: GLFW could not create the window\n", m_options.name);
        return false;
    }
    glfwSetWindowUserPointer(m_window, this);
    {
        std::lock_guard<std::mutex> lock(g_existingMutex);
        g_existing.push_back(this);
    }
    glfwSetMouseButtonCallback(m_window, onMouseButton);
    glfwSetCursorPosCallback(m_window, onCursorPos);
    glfwSetCursorEnterCallback(m_window, onCursorEnter);

    if (m_options.ordinary)
    {
        Kaiwa::Platform::Icon::apply(m_window);
    }
    else
    {
        // Never activated, off the taskbar and Alt-Tab: a click on it leaves
        // the foreground window where it was.
        Kaiwa::Platform::Overlay::configure(m_window, {/*topmost=*/true, /*noActivate=*/true, /*toolWindow=*/true});
        if (m_options.clickThrough)
        {
            Kaiwa::Platform::Overlay::setInputRegion(m_window, {});
        }
    }

    glfwMakeContextCurrent(m_window);
    glfwSwapInterval(0); // the main window already waits for vsync

    m_context = ImGui::CreateContext();
    ImGui::SetCurrentContext(m_context);
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
    io.ConfigFlags |= ImGuiConfigFlags_NoKeyboard;
    // The app's font in an atlas of its own: an atlas shared between two
    // renderer backends would be updated by both (spec 025 R3). Any size,
    // on demand - ImGui's fonts are dynamic.
    m_font = KaiwaUI::Fonts::addBundled(io.Fonts, 18.0f);
    ImGui_ImplOpenGL3_Init("#version 330");

    m_hand = glfwCreateStandardCursor(GLFW_HAND_CURSOR);
    m_arrow = glfwCreateStandardCursor(GLFW_ARROW_CURSOR);

    ImGui::SetCurrentContext(previousContext);
    glfwMakeContextCurrent(previousWindow);
    LOG_INFO("{}: created ({})\n", m_options.name,
             m_options.ordinary       ? "an ordinary window"
             : m_options.clickThrough ? "an overlay, click-through outside its region"
                                      : "an overlay");
    return true;
}

void HostWindow::place(int32_t x, int32_t y, int32_t width, int32_t height)
{
    RECORD_CALL();
    if (m_window == nullptr)
    {
        return;
    }
    int32_t actualX = 0, actualY = 0, actualWidth = 0, actualHeight = 0;
    glfwGetWindowPos(m_window, &actualX, &actualY);
    glfwGetWindowSize(m_window, &actualWidth, &actualHeight);
    if (actualX != x || actualY != y)
    {
        glfwSetWindowPos(m_window, x, y);
    }
    width = (std::max)(1, width);
    height = (std::max)(1, height);
    if (actualWidth != width || actualHeight != height)
    {
        glfwSetWindowSize(m_window, width, height);
    }
}

void HostWindow::show()
{
    RECORD_CALL();
    if (m_window == nullptr)
    {
        return;
    }
    if (m_options.ordinary)
    {
        if (glfwGetWindowAttrib(m_window, GLFW_ICONIFIED) == GLFW_TRUE)
        {
            glfwRestoreWindow(m_window);
        }
        glfwShowWindow(m_window);
        // In front of whatever else is open: the tour cuts its hole over it
        // and must find the page there, not a browser.
        glfwFocusWindow(m_window);
    }
    else
    {
        // Topmost again after showing: a show after a hide can leave it
        // below a window raised meanwhile.
        Kaiwa::Platform::Overlay::show(m_window);
    }
    if (!m_visible)
    {
        m_lastFrame = glfwGetTime();
    }
    m_visible = true;
}

void HostWindow::hide()
{
    m_dragging = false;
    RECORD_CALL();
    if (m_window != nullptr && m_visible)
    {
        glfwHideWindow(m_window);
    }
    m_visible = false;
    m_pointerInside = false;
    m_buttonEvents.clear();
}

bool HostWindow::visible() const
{
    return m_window != nullptr && m_visible;
}

bool HostWindow::minimised() const
{
    return m_window != nullptr && glfwGetWindowAttrib(m_window, GLFW_ICONIFIED) == GLFW_TRUE;
}

void HostWindow::raise()
{
    RECORD_CALL();
    if (visible() && !m_options.ordinary)
    {
        Kaiwa::Platform::Overlay::raise(m_window);
    }
}

void HostWindow::setInputRegion(const std::vector<Kaiwa::Platform::Rect> &rects)
{
    RECORD_CALL();
    if (m_window != nullptr && m_options.clickThrough)
    {
        Kaiwa::Platform::Overlay::setInputRegion(m_window, rects);
    }
}

void HostWindow::followPointer()
{
    RECORD_CALL();
    if (visible() && m_options.clickThrough)
    {
        Kaiwa::Platform::Overlay::updateInputRegion(m_window);
    }
}

void HostWindow::setTitle(const std::string &title)
{
    RECORD_CALL();
    if (m_window != nullptr)
    {
        glfwSetWindowTitle(m_window, title.c_str());
    }
}

bool HostWindow::takeCloseRequest()
{
    RECORD_CALL();
    if (m_window == nullptr || glfwWindowShouldClose(m_window) == GLFW_FALSE)
    {
        return false;
    }
    glfwSetWindowShouldClose(m_window, GLFW_FALSE);
    return true;
}

void HostWindow::dragTitleBar()
{
    RECORD_CALL();
    const auto &io = ImGui::GetIO();
    const ImVec2 pos = ImGui::GetWindowPos();
    const float titleHeight = ImGui::GetFrameHeight();
    // Reserve the rightmost title-height square for the close button.
    const ImVec2 end(pos.x + ImGui::GetWindowWidth() - titleHeight, pos.y + titleHeight);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(pos, end, false))
    {
        m_dragging = true;
        m_dragOffset = io.MousePos;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        m_dragging = false;
    }
    if (m_dragging && m_window)
    {
        int x, y, width, height;
        glfwGetWindowPos(m_window, &x, &y);
        glfwGetWindowSize(m_window, &width, &height);
        place(x + static_cast<int>(io.MousePos.x - m_dragOffset.x),
              y + static_cast<int>(io.MousePos.y - m_dragOffset.y), width, height);
    }
}

float HostWindow::scale() const
{
    if (m_window == nullptr)
    {
        return 1.0f;
    }
    float x = 1.0f;
    float y = 1.0f;
    glfwGetWindowContentScale(m_window, &x, &y);
    // Per window unit: where the system scales the framebuffer itself (a
    // Retina Mac: content scale 2, framebuffer twice the window), layout
    // needs none of it; elsewhere the two sizes are equal and this is the
    // content scale as before.
    int32_t fbW = 0;
    int32_t fbH = 0;
    int32_t winW = 0;
    int32_t winH = 0;
    glfwGetFramebufferSize(m_window, &fbW, &fbH);
    glfwGetWindowSize(m_window, &winW, &winH);
    if (fbW > 0 && winW > 0)
    {
        x /= static_cast<float>(fbW) / static_cast<float>(winW);
    }
    return x > 0.0f ? x : 1.0f;
}

ImFont *HostWindow::font() const
{
    return m_font;
}

GLFWwindow *HostWindow::window() const
{
    return m_window;
}

void HostWindow::withContext(const std::function<void()> &fn)
{
    RECORD_CALL();
    if (m_context == nullptr)
    {
        return;
    }
    ImGuiContext *previousContext = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(m_context);
    fn();
    ImGui::SetCurrentContext(previousContext);
}

void HostWindow::frame(const std::function<void()> &draw, const ImVec4 &clear, Kaiwa::Platform::Image *capture)
{
    if (capture != nullptr)
    {
        *capture = {};
    }
    RECORD_CALL();
    if (!visible() || m_context == nullptr)
    {
        return;
    }
    GLFWwindow *previousWindow = glfwGetCurrentContext();
    ImGuiContext *previousContext = ImGui::GetCurrentContext();

    // The main window's look, taken each frame so a theme switch follows.
    ImGuiStyle mainStyle;
    if (previousContext != nullptr)
    {
        mainStyle = ImGui::GetStyle();
    }
    glfwMakeContextCurrent(m_window);
    ImGui::SetCurrentContext(m_context);
    if (previousContext != nullptr)
    {
        ImGui::GetStyle() = mainStyle;
        // Not the main window's font size, though: that one is at 2x
        // (main.cc), this window's font at the size it is drawn.
        ImGui::GetStyle().FontScaleMain = 1.0f;
    }

    ImGuiIO &io = ImGui::GetIO();
    int32_t w = 0;
    int32_t h = 0;
    glfwGetFramebufferSize(m_window, &w, &h);
    // ImGui works in window units, the desktop's, where the pointer is
    // measured; the framebuffer may hold more pixels (a Retina Mac: twice).
    // Elsewhere the two are equal and this is what it always was.
    int32_t winW = 0;
    int32_t winH = 0;
    glfwGetWindowSize(m_window, &winW, &winH);
    io.DisplaySize = ImVec2(static_cast<float>(winW), static_cast<float>(winH));
    io.DisplayFramebufferScale = ImVec2(winW > 0 ? static_cast<float>(w) / static_cast<float>(winW) : 1.0f,
                                        winH > 0 ? static_cast<float>(h) / static_cast<float>(winH) : 1.0f);
    const double now = glfwGetTime();
    io.DeltaTime = static_cast<float>((std::max)(now - m_lastFrame, 1.0 / 240.0));
    m_lastFrame = now;

    int32_t wx = 0;
    int32_t wy = 0;
    glfwGetWindowPos(m_window, &wx, &wy);
    if (const auto cursor = Kaiwa::Platform::Display::pointer())
    {
        io.AddMousePosEvent(static_cast<float>(cursor->first - wx), static_cast<float>(cursor->second - wy));
    }
    else if (m_pointerInside)
    {
        io.AddMousePosEvent(static_cast<float>(m_pointerX), static_cast<float>(m_pointerY));
    }
    else
    {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    for (const bool down : m_buttonEvents)
    {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
    }
    m_buttonEvents.clear();

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    draw();
    ImGui::Render();

    glViewport(0, 0, w, h);
    glClearColor(clear.x, clear.y, clear.z, clear.w);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if (capture != nullptr)
    {
        capture->width = w;
        capture->height = h;
        capture->stride = w * 4;
        capture->originX = wx;
        capture->originY = wy;
        capture->scale = winW > 0 ? static_cast<float>(w) / static_cast<float>(winW) : 1.0f;
        std::vector<std::uint8_t> bottomUp(static_cast<std::size_t>(capture->stride) * static_cast<std::size_t>(h));
        GLint packAlignment = 0, readBuffer = 0;
        glGetIntegerv(GL_PACK_ALIGNMENT, &packAlignment);
        glGetIntegerv(GL_READ_BUFFER, &readBuffer);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadBuffer(GL_BACK);
        glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, bottomUp.data());
        glReadBuffer(static_cast<GLenum>(readBuffer));
        glPixelStorei(GL_PACK_ALIGNMENT, packAlignment);
        capture->pixels.resize(bottomUp.size());
        for (int32_t row = 0; row < h; ++row)
        {
            std::copy_n(
                bottomUp.data() + static_cast<std::size_t>(h - row - 1) * static_cast<std::size_t>(capture->stride),
                capture->stride,
                capture->pixels.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(capture->stride));
        }
    }
    glfwSwapBuffers(m_window);
    // The cursor only while the pointer is over this window's own content, and
    // the arrow back once when it leaves. macOS has one cursor for the whole
    // application, set whenever the pointer is inside a window's rectangle,
    // shown or not: the tour's full-screen dim and its caption each set theirs
    // every frame, and the pointer flashed between arrow and hand over the
    // caption's buttons (2026-09-30). Windows asks only the window under the
    // pointer, so it is unchanged there.
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow))
    {
        m_handShown = ImGui::GetMouseCursor() == ImGuiMouseCursor_Hand;
        glfwSetCursor(m_window, m_handShown ? m_hand : m_arrow);
    }
    else if (m_handShown)
    {
        m_handShown = false;
        glfwSetCursor(m_window, m_arrow);
    }

    ImGui::SetCurrentContext(previousContext);
    glfwMakeContextCurrent(previousWindow);
}

void HostWindow::destroy()
{
    RECORD_CALL();
    if (m_window == nullptr)
    {
        return;
    }
    GLFWwindow *previousWindow = glfwGetCurrentContext();
    ImGuiContext *previousContext = ImGui::GetCurrentContext();
    glfwMakeContextCurrent(m_window);
    ImGui::SetCurrentContext(m_context);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::SetCurrentContext(previousContext == m_context ? nullptr : previousContext);
    ImGui::DestroyContext(m_context);
    m_context = nullptr;
    m_font = nullptr;
    glfwMakeContextCurrent(previousWindow == m_window ? nullptr : previousWindow);
    glfwDestroyCursor(m_hand);
    glfwDestroyCursor(m_arrow);
    m_hand = nullptr;
    m_arrow = nullptr;
    glfwDestroyWindow(m_window);
    m_window = nullptr;
    m_visible = false;
}

} // namespace KaiwaUI
