/// @file menu_window.cc
/// @brief The tray menu as a window (spec 026 T064). See the header.

#include "menu_window.hpp"

#include "kaiwa_app.hpp"
#include "kaiwa_theme.hpp"
#include "logger/log.hpp"
#include "tray.hpp"
#include "ui_text.hpp"

#include "imgui.h"
#include <GLFW/glfw3.h>

#include "metrics/profiler.hpp"
#include "window_show.hpp"

namespace KaiwaMenu
{

namespace
{
namespace ui = KaiwaUI::Text;

bool g_explain = false;   ///< show the no-tray explanation this time
bool g_explained = false; ///< it has been shown this run
constexpr int kWidth = 420;
} // namespace

void open(bool becauseNoTray)
{
    RECORD_CALL();
    g_explain = becauseNoTray && !g_explained;
    g_explained = g_explained || becauseNoTray;
    LOG_INFO("Menu window opened{}\n", becauseNoTray ? " (no tray on this desktop)" : "");
    kaiwaCurrentMode.store(KaiwaMode::Menu, std::memory_order_relaxed);
}

void draw()
{
    RECORD_CALL();
    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    if (glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH) == GLFW_TRUE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    }
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        restoreAndShow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }

    const Kaiwa::Platform::TrayMenu menu = KaiwaTray::buildMenu();
    // Sized to what it holds, so a short menu is a short window.
    const float line = ImGui::GetFrameHeightWithSpacing();
    int height = static_cast<int>(line * static_cast<float>(menu.items.size() + 2) + 40.0f);
    if (g_explain)
    {
        height += 110;
    }
    // Placed and sized when it opens (from Idle the overlay is transparent).
    if (glfwGetWindowOpacity(overlayWindow) < 0.5f)
    {
        glfwSetWindowSize(overlayWindow, kWidth, height);
        centerWindowOnCursorMonitor(overlayWindow, kWidth, height);
    }
    glfwSetWindowOpacity(overlayWindow, 1.0f);
    int fbW = 0;
    int fbH = 0;
    glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
    if (fbW <= 0 || fbH <= 0)
    {
        return;
    }

    kaiwaClearToGround();
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::Begin(ui::label("menu.title", "KaiwaLensMenu"), nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoCollapse);
    if (g_explain)
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(ui::tr("menu.no_tray"));
        ImGui::PopTextWrapPos();
        ImGui::Separator();
    }
    const float width = ImGui::GetContentRegionAvail().x;
    int chosen = 0;
    for (const auto &item : menu.items)
    {
        if (item.separator)
        {
            ImGui::Separator();
            continue;
        }
        ImGui::BeginDisabled(!item.enabled);
        if (ImGui::Button(item.label.c_str(), ImVec2(width, 0)))
        {
            chosen = item.id;
        }
        ImGui::EndDisabled();
    }
    const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    ImGui::End();

    if (chosen != 0)
    {
        g_explain = false;
        LOG_INFO("Menu window: item {} chosen\n", chosen);
        KaiwaTray::onCommand(chosen);
        // An entry that opens a window has changed the mode; one that does
        // its work in place (updates, the profile) leaves the menu open.
    }
    else if (escape)
    {
        g_explain = false;
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    }
}

} // namespace KaiwaMenu
