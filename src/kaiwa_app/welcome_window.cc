/// @file welcome_window.cc
/// @brief What changed since last time - and the door into the focus tour.
///
/// Until spec 023 this file also held the tour: five pages of text that
/// described an interface appearing somewhere else. The focus tour replaced
/// it (focus_tour.cc) and it is gone rather than kept beside the new one
/// (FR-019). What remains is What's New, and `showTour`, which every "Show
/// me around" button calls and which now opens the focus tour.

#include "welcome_window.hpp"

#include "focus_tour.hpp"
#include "kaiwa_theme.hpp"
#include "kaiwalens.hpp"
#include "logger/log.hpp"
#include "release_notes.hpp"
#include "settings/manager.hpp"
#include "ui_text.hpp"

#include "imgui.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "metrics/profiler.hpp"

#include <string>
#include <vector>
#include "window_show.hpp"

namespace KaiwaUI::Welcome
{

namespace ui = KaiwaUI::Text;

namespace
{

/// Where the greeting's memory lives. `last_seen_version` is also what
/// decides whether there is a greeting at all, so it is written the moment
/// one is shown rather than when it is dismissed — a user who closes the
/// window with the X should not be shown the same notes at every launch.
constexpr const char *kKeyLastSeen = "app.last_seen_version";
/// The old tour's completion. Read, never written any more: it is how a
/// learner who finished the old tour is told apart from a newcomer, so the
/// new one is offered to them rather than started (FR-018).
constexpr const char *kKeyTourDone = "app.tour_done";

enum class Screen
{
    Hidden,
    WhatsNew
};

struct State
{
    Screen screen = Screen::Hidden;
    std::vector<Release::Entry> notes;
    std::string version;
};

State g_state;

/// Remember that this version has been greeted. Written when the greeting
/// is SHOWN, not when it is dismissed: the alternative is a window that
/// returns every launch until somebody finds the right button.
void markSeen()
{
    auto &settings = Settings::SettingsManager::get();
    settings.setString(kKeyLastSeen, KAIWA_VERSION);
    settings.save();
}

/// The overlay, set up the way every full-screen panel in this shell sets it
/// up. Copied from first_run_window rather than shared because the two
/// differ in one line and a helper taking four booleans would be worse.
bool takeTheScreen()
{
    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
        centerWindowOnCursorMonitor(overlayWindow, 720, 560);
        restoreAndShow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }
    glfwSetWindowOpacity(overlayWindow, 0.97f);

    int fbW = 0, fbH = 0, wW = 0, wH = 0;
    glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
    glfwGetWindowSize(overlayWindow, &wW, &wH);
    return fbW > 0 && fbH > 0 && wW > 0 && wH > 0;
}

void closeAndHide()
{
    g_state.screen = Screen::Hidden;
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    glfwSetWindowOpacity(overlayWindow, 0.0f);
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
}

void drawWhatsNew()
{
    const KaiwaPalette &palette = kaiwaTheme();

    ImGui::SetWindowFontScale(0.62f);
    ImGui::TextColored(palette.accentText, "%s", ui::fill("welcome.heading", {{"version", KAIWA_VERSION}}).c_str());
    ImGui::SetWindowFontScale(0.5f);
    ImGui::Spacing();
    // The notes are English whatever the interface language (FR-024):
    // say so, rather than let them read as a translation that failed.
    if (!g_state.notes.empty() && ui::currentCode() != "en")
    {
        kaiwaHint(ui::tr("welcome.notes_in_english"));
        ImGui::Spacing();
    }

    const float buttonRow = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y;
    ImGui::BeginChild("##notes", ImVec2(0, ImGui::GetWindowHeight() - ImGui::GetCursorPosY() - buttonRow),
                      ImGuiChildFlags_None);
    if (g_state.notes.empty())
    {
        // Updated, but nothing written down for the versions in between.
        // Say that rather than showing an empty panel that reads as broken.
        ImGui::TextWrapped("%s", ui::tr("welcome.no_notes"));
    }
    for (const Release::Entry &entry : g_state.notes)
    {
        ImGui::SetWindowFontScale(0.56f);
        if (entry.headline.empty())
        {
            ImGui::TextColored(palette.accentText, "%s", entry.version.c_str());
        }
        else
        {
            ImGui::TextColored(palette.accentText, "%s", entry.headline.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s", entry.version.c_str());
        }
        ImGui::SetWindowFontScale(0.5f);
        ImGui::Spacing();
        for (const std::string &item : entry.items)
        {
            ImGui::Bullet();
            ImGui::SameLine();
            ImGui::TextWrapped("%s", item.c_str());
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
    }
    ImGui::EndChild();

    ImGui::Separator();
    if (kaiwaButton(ui::label("welcome.continue"), ImVec2(140, 32)))
    {
        closeAndHide();
    }
    ImGui::SameLine();
    if (kaiwaButton(ui::label("welcome.show_tour"), ImVec2(160, 32)))
    {
        showTour();
    }
}

} // namespace

void armAtStartup()
{
    RECORD_CALL();
    auto &settings = Settings::SettingsManager::get();
    const std::string current = KAIWA_VERSION;
    const std::string lastSeen = settings.getString(kKeyLastSeen, "");
    const bool tourDone = settings.getBool(kKeyTourDone, false);
    g_state.version = current;

    switch (Release::decideGreeting(current, lastSeen, tourDone))
    {
    case Release::Greeting::Tour:
        // Nothing drawn here any more. The focus tour starts itself once
        // the dictionaries are in (FocusTour::maybeAutoStart, called from
        // the main loop) - a tour of a product that cannot look anything up
        // yet would teach a shortcut that finds nothing.
        g_state.screen = Screen::Hidden;
        markSeen();
        LOG_INFO("Welcome: first run; the focus tour starts once the dictionaries are installed\n");
        break;
    case Release::Greeting::WhatsNew:
        g_state.notes = Release::entriesSince(Release::embeddedNotes(), lastSeen, current);
        g_state.screen = Screen::WhatsNew;
        markSeen();
        LOG_INFO("Welcome: updated {} -> {}, {} release note(s)\n", lastSeen, current, g_state.notes.size());
        break;
    case Release::Greeting::None:
        g_state.screen = Screen::Hidden;
        break;
    }
}

bool active()
{
    return g_state.screen != Screen::Hidden;
}

void showTour()
{
    // From What's New or Settings. The panel it was opened from closes: the
    // tour dims the screen around what it points at, and a full-screen
    // panel left open underneath would be all it could point at.
    if (g_state.screen != Screen::Hidden)
    {
        closeAndHide();
    }
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    FocusTour::start(Tour::ChapterId::Reading);
}

void showWhatsNew()
{
    // Opened deliberately, so show the notes for this build rather than
    // whatever happens to be newer than the recorded version - by now that
    // is this build, and the panel would be empty.
    const auto &all = Release::embeddedNotes();
    g_state.notes = Release::entriesSince(all, "", KAIWA_VERSION);
    g_state.screen = Screen::WhatsNew;
    markSeen();
}

void draw()
{
    RECORD_CALL();
    if (g_state.screen == Screen::Hidden || !takeTheScreen())
    {
        return;
    }

    kaiwaClearToGround();
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    ImGui::Begin(ui::label("welcome.title", "KaiwaLensWelcome"), nullptr, flags);
    drawWhatsNew();
    ImGui::End();
    ImGui::SetWindowFontScale(1.0f);
}

} // namespace KaiwaUI::Welcome
