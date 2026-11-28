/**
 * @file popup_host_window.cc
 * @brief The capture popups' own window (spec 025 T023, research R3).
 */

#include "popup_host_window.hh"

#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <cstdint>
#include <GLFW/glfw3.h>

#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/overlay.hh"

#include "app_fonts.hh"
#include "jtext/jtext_widget.hh"
#include "logger/log.hpp"
#include "window_identity.hh"
#include "metrics/profiler.hh"

#include <algorithm>
#include <cfloat>
#include <vector>

namespace KaiwaUI::PopupHost
{
namespace
{

GLFWwindow *g_window = nullptr;
ImGuiContext *g_context = nullptr;
std::vector<Rect> g_hitRects;
Rect g_area;
bool g_visible = false;
double g_lastFrame = 0.0;
GLFWcursor *g_hand = nullptr;
GLFWcursor *g_arrow = nullptr;
/// Button changes since the last frame, in order: a press and its release
/// inside one frame are both seen, which sampling the state would miss.
std::vector<bool> g_buttonEvents;

/// The popups' rectangles as the platform wants them: in the host's own
/// pixels. Clicks inside reach the popups; everywhere else they go through
/// to the video (spec 025 R3, spec 026 T016: how is the platform's).
void applyInputRegion()
{
    std::vector<Kaiwa::Platform::Rect> region;
    region.reserve(g_hitRects.size());
    for (const Rect &r : g_hitRects)
    {
        region.push_back({r.left - g_area.left, r.top - g_area.top, r.right - r.left, r.bottom - r.top});
    }
    Kaiwa::Platform::Overlay::setInputRegion(g_window, region);
}

/// The pointer as the host's own window sees it: where the platform cannot
/// say where the pointer is on the screen (a Wayland session, research R4),
/// the host still gets motion over its popups - they are an X window's
/// input region - and that is where hover matters.
bool g_pointerInside = false;
double g_pointerX = 0.0;
double g_pointerY = 0.0;

void onMouseButton(GLFWwindow *, int32_t button, int32_t action, int32_t)
{
    if (button == GLFW_MOUSE_BUTTON_LEFT)
    {
        g_buttonEvents.push_back(action == GLFW_PRESS);
    }
}

void onCursorPos(GLFWwindow *, double x, double y)
{
    g_pointerInside = true;
    g_pointerX = x;
    g_pointerY = y;
}

void onCursorEnter(GLFWwindow *, int32_t entered)
{
    g_pointerInside = entered == GLFW_TRUE;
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
    applyContextHints();
    hintKaiwaWindowIdentity();
    g_window = glfwCreateWindow(64, 64, "KaiwaLens popups", nullptr, nullptr);
    glfwDefaultWindowHints();
    if (g_window == nullptr)
    {
        LOG_ERROR("Popup host: GLFW could not create the window\n");
        return false;
    }

    // Tool window, never activated: not in the taskbar, not in Alt-Tab, and
    // a click on it leaves the foreground window where it was. Pass-through
    // everywhere from the start: no popup is up yet.
    Kaiwa::Platform::Overlay::configure(g_window, {/*topmost=*/true, /*noActivate=*/true, /*toolWindow=*/true});
    Kaiwa::Platform::Overlay::setInputRegion(g_window, {});
    glfwSetMouseButtonCallback(g_window, onMouseButton);
    glfwSetCursorPosCallback(g_window, onCursorPos);
    glfwSetCursorEnterCallback(g_window, onCursorEnter);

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
    KaiwaUI::Fonts::addBundled(io.Fonts, 21.0f, JText::installVerticalFont); // columns too (R12)
    ImGui::GetStyle().FontScaleMain = 2.0f;                                  // as main.cc sizes it
    ImGui_ImplOpenGL3_Init("#version 330");

    g_hand = glfwCreateStandardCursor(GLFW_HAND_CURSOR);
    g_arrow = glfwCreateStandardCursor(GLFW_ARROW_CURSOR);

    ImGui::SetCurrentContext(previousContext);
    glfwMakeContextCurrent(previousWindow);
    LOG_INFO("Popup host: created (per-pixel alpha, click-through outside popups)\n");
    return true;
}

} // namespace

GLFWwindow *window()
{
    return g_window;
}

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
    Kaiwa::Platform::Overlay::show(g_window);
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
    g_pointerInside = false;
    g_hitRects.clear();
    g_buttonEvents.clear();
    if (g_window != nullptr)
    {
        applyInputRegion();
    }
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
    if (g_window != nullptr)
    {
        applyInputRegion();
    }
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
    int32_t w = 0;
    int32_t h = 0;
    glfwGetFramebufferSize(g_window, &w, &h);
    // Window units, where the pointer is measured; the framebuffer may hold
    // more pixels (a Retina Mac: twice). Elsewhere the two are equal.
    int32_t winW = 0;
    int32_t winH = 0;
    glfwGetWindowSize(g_window, &winW, &winH);
    io.DisplaySize = ImVec2(static_cast<float>(winW), static_cast<float>(winH));
    io.DisplayFramebufferScale = ImVec2(winW > 0 ? static_cast<float>(w) / static_cast<float>(winW) : 1.0f,
                                        winH > 0 ? static_cast<float>(h) / static_cast<float>(winH) : 1.0f);
    const double now = glfwGetTime();
    io.DeltaTime = static_cast<float>((std::max)(now - g_lastFrame, 1.0 / 240.0));
    g_lastFrame = now;

    // Input by hand: the pointer wherever it is on the screen (hover works
    // without focus, as it must - the host never has focus), the button
    // from GLFW, which only sees clicks the pass-through let reach it.
    Kaiwa::Platform::Overlay::updateInputRegion(g_window);
    if (const auto cursor = Kaiwa::Platform::Display::pointer())
    {
        io.AddMousePosEvent(static_cast<float>(cursor->first - g_area.left),
                            static_cast<float>(cursor->second - g_area.top));
    }
    else if (g_pointerInside)
    {
        io.AddMousePosEvent(static_cast<float>(g_pointerX), static_cast<float>(g_pointerY));
    }
    else
    {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); // nowhere the system will say
    }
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

    // The hand over a word: ImGui asks, GLFW sets it on this window - only
    // while the pointer is over a popup, and the arrow back once when it
    // leaves. macOS has one cursor for the application, set whenever the
    // pointer is inside a window's rectangle, and every window setting its
    // own each frame made it flash (host_window.cc says more).
    static bool handShown = false;
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow))
    {
        handShown = ImGui::GetMouseCursor() == ImGuiMouseCursor_Hand;
        glfwSetCursor(g_window, handShown ? g_hand : g_arrow);
    }
    else if (handShown)
    {
        handShown = false;
        glfwSetCursor(g_window, g_arrow);
    }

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
