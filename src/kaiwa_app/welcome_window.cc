/// @file welcome_window.cc
/// @brief What changed since last time - and the door into the tour.
///
/// Until spec 023 this file also held the tour: five pages of text that
/// described an interface appearing somewhere else. What remains is What's
/// New, and `showTour`, which every "Show me around" button calls and which
/// opens the tour on its pretend screen (spec 031; tour/tour_window).

#include "tour/tour_window.hh"
#include "welcome_window.hh"

#include "kaiwa_theme.hh"
#include "kaiwalens.hh"
#include "logger/log.hpp"
#include "release_notes.hh"
#include "settings/manager.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"

#include "imgui.h"
#define GLFW_INCLUDE_NONE
#include <cstdint>
#include <GLFW/glfw3.h>

#include "metrics/profiler.hh"

#include <string>
#include <vector>
#include "window_show.hh"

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
    /// What's New offers the new tour this time (FR-017).
    bool offerTour = false;
};

State g_state;

/// Remember that this version has been greeted. Written when the greeting
/// is SHOWN, not when it is dismissed: the alternative is a window that
/// returns every launch until somebody finds the right button.
void markSeen()
{
    auto &settings = Settings::SettingsManager::get();
    settings.setString(kKeyLastSeen, KAIWA_VERSION);
    KaiwaUI::Tasks::saveSettings();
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
    glfwSetWindowOpacity(overlayWindow, 1.0f);

    int32_t fbW = 0, fbH = 0, wW = 0, wH = 0;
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

    kaiwaPushFontScale(0.62f);
    ImGui::TextColored(palette.accentText, "%s", ui::fill("welcome.heading", {{"version", KAIWA_VERSION}}).c_str());
    ImGui::PopFont();
    kaiwaPushFontScale(0.5f);
    ImGui::Spacing();
    // The new tour, offered once to whoever finished the old one (spec 031
    // FR-017): the offer is the line and the Show me around below it.
    if (g_state.offerTour)
    {
        kaiwaHint(ui::tr("welcome.new_tour"));
        ImGui::Spacing();
        auto &settings = Settings::SettingsManager::get();
        if (!settings.getBool("tour.offered", false))
        {
            settings.setBool("tour.offered", true);
#ifndef KAIWA_UI_TESTS
            KaiwaUI::Tasks::saveSettings();
#endif
        }
    }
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
        kaiwaPushFontScale(0.56f / 0.5f); // 0.56 of the 2x size, in the body's 0.5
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
        ImGui::PopFont();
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
    ImGui::PopFont();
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
        // Nothing drawn here. The tour opens by itself once the first-run
        // setup is answered (Tour::Window::maybeAutoStart, called from the
        // main loop) - before the dictionaries arrive: it needs none.
        g_state.screen = Screen::Hidden;
        markSeen();
        LOG_INFO("Welcome: first run; the tour opens once setup is answered\n");
        break;
    case Release::Greeting::WhatsNew:
        g_state.notes = Release::entriesSince(Release::embeddedNotes(), lastSeen, current);
        g_state.screen = Screen::WhatsNew;
        g_state.offerTour = Release::offerNewTour(tourDone, settings.getBool("tour.offered", false),
                                                  settings.getString("tour.reading", "not_started") != "not_started");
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
    // From What's New or Settings: the tour on its pretend screen (spec 031
    // T025; spec 023's live tour is no longer reached from here). The panel
    // it was opened from closes; the tour takes the main window.
    if (g_state.screen != Screen::Hidden)
    {
        closeAndHide();
    }
    Tour::Window::start(Tour::ChapterId::Reading);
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
}

} // namespace KaiwaUI::Welcome
