/**
 * @file popup_host_window.cc
 * @brief The capture popups' own window (spec 025 T023, research R3).
 */

#include "popup_host_window.hpp"

#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include <Windows.h>
#include <commctrl.h>
#include <windowsx.h>

#include "jtext/jtext_widget.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

#define INCBIN_PREFIX font_
#include "../kaiwa_core/cpp/incbin.h"
INCBIN_EXTERN(FontNotoSans);

#include <algorithm>
#include <vector>

namespace KaiwaUI::PopupHost
{
namespace
{

GLFWwindow *g_window = nullptr;
ImGuiContext *g_context = nullptr;
std::vector<unsigned char> g_fontData; ///< The atlas does not own it; this does.
std::vector<Rect> g_hitRects;
Rect g_area;
bool g_visible = false;
double g_lastFrame = 0.0;
GLFWcursor *g_hand = nullptr;
GLFWcursor *g_arrow = nullptr;
bool g_passThrough = true;
/// Button changes since the last frame, in order: a press and its release
/// inside one frame are both seen, which sampling the state would miss.
std::vector<bool> g_buttonEvents;

bool overPopup(int x, int y)
{
    return std::any_of(g_hitRects.begin(), g_hitRects.end(),
                       [&](const Rect &r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; });
}

/// Whether the whole window lets the pointer through. WS_EX_TRANSPARENT on
/// a layered window is the only click-through Windows gives across
/// processes - HTTRANSPARENT from WM_NCHITTEST reaches only windows of the
/// same thread, so the video under a popup would never get its clicks.
/// Only this bit changes; the window stays layered the way GLFW's own
/// passthrough leaves it, so its composition never does.
void setPassThrough(bool on)
{
    if (on == g_passThrough || g_window == nullptr)
    {
        return;
    }
    HWND hwnd = glfwGetWin32Window(g_window);
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, on ? (style | WS_EX_TRANSPARENT) : (style & ~WS_EX_TRANSPARENT));
    g_passThrough = on;
}

void onMouseButton(GLFWwindow *, int button, int action, int)
{
    if (button == GLFW_MOUSE_BUTTON_LEFT)
    {
        g_buttonEvents.push_back(action == GLFW_PRESS);
    }
}

/// Above GLFW's own procedure. The pass-through bit follows the pointer a
/// frame late; this answers for the frame between, and for the card, which
/// is the same thread's window and so the one place HTTRANSPARENT works.
LRESULT CALLBACK hitTestProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
    if (msg == WM_NCHITTEST && !overPopup(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)))
    {
        return HTTRANSPARENT;
    }
    if (msg == WM_MOUSEACTIVATE)
    {
        // Never the active window: a click on a word must not take the
        // keyboard from the video or the page the capture came from.
        return MA_NOACTIVATE;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

bool create()
{
    RECORD_CALL();
    if (g_window != nullptr)
    {
        return true;
    }
    GLFWwindow *previousWindow = glfwGetCurrentContext();
    ImGuiContext *previousContext = ImGui::GetCurrentContext();

    // The hint applies to the window created NEXT - which is why the same
    // hint in window.cc, set after its window existed, never did (R3).
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    glfwWindowHint(GLFW_FLOATING, GLFW_TRUE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    g_window = glfwCreateWindow(64, 64, "KaiwaLens popups", nullptr, nullptr);
    glfwDefaultWindowHints();
    if (g_window == nullptr)
    {
        LOG_ERROR("Popup host: GLFW could not create the window\n");
        return false;
    }

    // Tool window, never activated: not in the taskbar, not in Alt-Tab, and
    // a click on it leaves the foreground window where it was.
    HWND hwnd = glfwGetWin32Window(g_window);
    // Layered and pass-through from the start, exactly as
    // glfwSetWindowAttrib(GLFW_MOUSE_PASSTHROUGH) makes a window; after this
    // only WS_EX_TRANSPARENT is ever changed (setPassThrough).
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
                      GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST |
                          WS_EX_LAYERED | WS_EX_TRANSPARENT);
    SetLayeredWindowAttributes(hwnd, 0, 0, 0);
    g_passThrough = true;
    SetWindowSubclass(hwnd, hitTestProc, 1, 0);
    glfwSetMouseButtonCallback(g_window, onMouseButton);

    glfwMakeContextCurrent(g_window);
    glfwSwapInterval(0); // the main window already waits for vsync; a second wait would halve the frame rate

    g_context = ImGui::CreateContext();
    ImGui::SetCurrentContext(g_context);
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
    io.ConfigFlags |= ImGuiConfigFlags_NoKeyboard;
    if (previousContext != nullptr)
    {
        // The same look as the main window: the widget draws Ink from the
        // style, and the palette is global.
        ImGuiStyle &style = ImGui::GetStyle();
        ImGui::SetCurrentContext(previousContext);
        const ImGuiStyle mainStyle = ImGui::GetStyle();
        ImGui::SetCurrentContext(g_context);
        style = mainStyle;
    }
    // The same font at the same size as the main window, in an atlas of its
    // own: an atlas shared between two renderer backends would be updated
    // by both (research R3).
    g_fontData.assign(font_FontNotoSansData, font_FontNotoSansData + font_FontNotoSansSize);
    ImFontConfig fontCfg;
    fontCfg.FontDataOwnedByAtlas = false;
    JText::installVerticalFont(fontCfg, g_fontData); // the popups' columns (spec 025 R12)
    io.Fonts->AddFontFromMemoryTTF(g_fontData.data(), static_cast<int>(g_fontData.size()), 21.0f, &fontCfg)->Scale =
        2.0f;
    ImGui_ImplOpenGL3_Init("#version 330");

    g_hand = glfwCreateStandardCursor(GLFW_HAND_CURSOR);
    g_arrow = glfwCreateStandardCursor(GLFW_ARROW_CURSOR);

    ImGui::SetCurrentContext(previousContext);
    glfwMakeContextCurrent(previousWindow);
    LOG_INFO("Popup host: created (per-pixel alpha, click-through outside popups)\n");
    return true;
}

} // namespace

bool show(const Rect &area)
{
    RECORD_CALL();
    if (!create())
    {
        return false;
    }
    g_area = area;
    glfwSetWindowPos(g_window, area.left, area.top);
    glfwSetWindowSize(g_window, (std::max)(1, area.right - area.left), (std::max)(1, area.bottom - area.top));
    if (!g_visible)
    {
        glfwShowWindow(g_window);
        g_visible = true;
        g_lastFrame = glfwGetTime();
    }
    // Topmost again after showing: GLFW_FLOATING sets it at creation, and a
    // show after a hide can leave it below a window raised meanwhile.
    SetWindowPos(glfwGetWin32Window(g_window), HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return true;
}

void hide()
{
    RECORD_CALL();
    if (g_window != nullptr && g_visible)
    {
        glfwHideWindow(g_window);
    }
    g_visible = false;
    g_hitRects.clear();
    g_buttonEvents.clear();
    setPassThrough(true);
}

bool visible()
{
    return g_visible;
}

ImVec2 origin()
{
    return ImVec2(static_cast<float>(g_area.left), static_cast<float>(g_area.top));
}

void setHitRects(std::vector<Rect> rects)
{
    g_hitRects = std::move(rects);
}

void frame(const std::function<void()> &draw)
{
    RECORD_CALL();
    if (!g_visible || g_window == nullptr || g_context == nullptr)
    {
        return;
    }
    GLFWwindow *previousWindow = glfwGetCurrentContext();
    ImGuiContext *previousContext = ImGui::GetCurrentContext();
    glfwMakeContextCurrent(g_window);
    ImGui::SetCurrentContext(g_context);

    ImGuiIO &io = ImGui::GetIO();
    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(g_window, &w, &h);
    io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    const double now = glfwGetTime();
    io.DeltaTime = static_cast<float>((std::max)(now - g_lastFrame, 1.0 / 240.0));
    g_lastFrame = now;

    // Input by hand: the pointer wherever it is on the screen (hover works
    // without focus, as it must - the host never has focus), the button
    // from GLFW, which only sees clicks the pass-through let reach it.
    POINT cursor{};
    GetCursorPos(&cursor);
    setPassThrough(!overPopup(cursor.x, cursor.y));
    io.AddMousePosEvent(static_cast<float>(cursor.x - g_area.left), static_cast<float>(cursor.y - g_area.top));
    for (const bool down : g_buttonEvents)
    {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
    }
    g_buttonEvents.clear();

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    draw();
    ImGui::Render();

    glViewport(0, 0, w, h);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(g_window);

    // The hand over a word: ImGui asks, GLFW sets it on this window.
    glfwSetCursor(g_window, ImGui::GetMouseCursor() == ImGuiMouseCursor_Hand ? g_hand : g_arrow);

    ImGui::SetCurrentContext(previousContext);
    glfwMakeContextCurrent(previousWindow);
}

void shutdown()
{
    RECORD_CALL();
    if (g_window == nullptr)
    {
        return;
    }
    GLFWwindow *previousWindow = glfwGetCurrentContext();
    ImGuiContext *previousContext = ImGui::GetCurrentContext();
    glfwMakeContextCurrent(g_window);
    ImGui::SetCurrentContext(g_context);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::SetCurrentContext(previousContext == g_context ? nullptr : previousContext);
    ImGui::DestroyContext(g_context);
    g_context = nullptr;
    glfwMakeContextCurrent(previousWindow == g_window ? nullptr : previousWindow);
    glfwDestroyCursor(g_hand);
    glfwDestroyCursor(g_arrow);
    glfwDestroyWindow(g_window);
    g_window = nullptr;
    g_visible = false;
}

} // namespace KaiwaUI::PopupHost
