/// @file welcome_window.cc
/// @brief The tour, and what changed since last time.

#include "welcome_window.hpp"

#include "kaiwa_theme.hpp"
#include "kaiwalens.hpp"
#include "logger/log.hpp"
#include "release_notes.hpp"
#include "settings/manager.hpp"

#include "imgui.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "metrics/profiler.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace KaiwaUI::Welcome
{

namespace
{

/// Where the greeting's memory lives. `last_seen_version` is also what
/// decides whether there is a greeting at all, so it is written the moment
/// one is shown rather than when it is dismissed — a user who closes the
/// window with the X should not be shown the same notes at every launch.
constexpr const char *kKeyLastSeen = "app.last_seen_version";
constexpr const char *kKeyTourDone = "app.tour_done";
constexpr const char *kKeyTourStep = "app.tour_step";

enum class Screen
{
    Hidden,
    Tour,
    WhatsNew
};

/// One page of the tour.
///
/// `waitsFor` is the mode the learner has to reach for the step to count.
/// `Idle` means there is nothing to press — the first and last pages.
struct Step
{
    const char *title;
    const char *body;
    const char *settingsKey; ///< Which hotkey to print; nullptr for none.
    const char *fallbackKey;
    KaiwaMode waitsFor;
};

/// The tour, in the order a person meets the product.
///
/// Every shortcut is READ FROM SETTINGS rather than written here, so a
/// rebound key cannot leave the tour teaching a chord that does nothing.
/// The fallback is only used when the setting is missing entirely.
constexpr std::array<Step, 5> kSteps = {{
    {"KaiwaLens reads the Japanese on your screen",
     "It works on anything you can see: a web page, a game, a video, a PDF. Four short steps and you will have "
     "used all of it.\n\nYou can stop at any point. This tour is in Settings whenever you want it back.",
     nullptr, nullptr, KaiwaMode::Idle},

    {"Read anything on screen",
     "Press the shortcut below, then drag a box around some Japanese text.\n\nThe words come back on top of it. "
     "Point at one to see its reading and meaning.",
     "hotkeys.capture", "Ctrl+Alt+X", KaiwaMode::OCR},

    {"Follow along with a video",
     "Press the shortcut below and drag a box around the subtitles.\n\nKaiwaLens rereads that box whenever it "
     "changes and shows the line with a reading above each word. Your video keeps playing and keeps focus.",
     "hotkeys.watch", "Ctrl+Alt+W", KaiwaMode::WatchSelect},

    {"Look a word up directly",
     "Press the shortcut below to search the dictionary by word, reading or meaning.\n\nEverything you look up "
     "is remembered, which is what colours the words you have seen before.",
     "hotkeys.dictionary", "Ctrl+Alt+S", KaiwaMode::Dictionary},

    {"Practise what you have read",
     "\"Word games\" in the tray menu opens a set of games built from the dictionary, and a daily run of new "
     "words at your level.\n\nThat is everything. Close this and start reading something.",
     nullptr, nullptr, KaiwaMode::Idle},
}};

struct State
{
    Screen screen = Screen::Hidden;
    int step = 0;
    /// Steps the learner has completed, by index. Kept rather than derived
    /// so a step already done stays done when they page back to it.
    std::array<bool, kSteps.size()> done{};
    /// What the tour is waiting for, and whether it has happened. Set when
    /// a page is shown, read when the tour is drawn again.
    KaiwaMode awaited = KaiwaMode::Idle;
    bool awaitedSeen = false;
    std::vector<Release::Entry> notes;
    std::string version;
};

State g_state;

std::string hotkeyFor(const Step &step)
{
    if (step.settingsKey == nullptr)
    {
        return {};
    }
    const std::string bound = Settings::SettingsManager::get().getString(step.settingsKey, step.fallbackKey);
    return bound.empty() ? std::string(step.fallbackKey) : bound;
}

/// Remember that this version has been greeted. Written when the greeting
/// is SHOWN, not when it is dismissed: the alternative is a window that
/// returns every launch until somebody finds the right button.
void markSeen()
{
    auto &settings = Settings::SettingsManager::get();
    settings.setString(kKeyLastSeen, KAIWA_VERSION);
    settings.save();
}

void armStep(int index)
{
    g_state.step = index;
    g_state.awaited = KaiwaMode::Idle;
    g_state.awaitedSeen = false;
    if (index >= 0 && index < static_cast<int>(kSteps.size()))
    {
        g_state.awaited = kSteps[static_cast<std::size_t>(index)].waitsFor;
    }
    auto &settings = Settings::SettingsManager::get();
    settings.setInt(kKeyTourStep, index);
    settings.save();
}

void finishTour()
{
    g_state.screen = Screen::Hidden;
    auto &settings = Settings::SettingsManager::get();
    settings.setBool(kKeyTourDone, true);
    settings.setInt(kKeyTourStep, 0);
    settings.save();
    markSeen();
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
        glfwRestoreWindow(overlayWindow);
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

void drawTour()
{
    const KaiwaPalette &palette = kaiwaTheme();
    const std::size_t index = static_cast<std::size_t>(g_state.step);
    const Step &step = kSteps[index];

    // A step completes while this window is not on screen, so the check
    // belongs here, at the top of the frame after it happened.
    if (step.waitsFor != KaiwaMode::Idle && g_state.awaitedSeen)
    {
        g_state.done[index] = true;
    }

    ImGui::SetWindowFontScale(0.62f);
    ImGui::TextColored(palette.accentText, "%s", step.title);
    ImGui::SetWindowFontScale(0.5f);
    ImGui::Spacing();
    ImGui::TextWrapped("%s", step.body);
    ImGui::Spacing();

    if (step.settingsKey != nullptr)
    {
        ImGui::Spacing();
        const std::string key = hotkeyFor(step);
        ImGui::SetWindowFontScale(0.9f);
        ImGui::TextColored(palette.accentText, "%s", key.c_str());
        ImGui::SetWindowFontScale(0.5f);
        ImGui::Spacing();
        if (g_state.done[index])
        {
            kaiwaStatusText(KaiwaStatus::Success, "Done");
        }
        else
        {
            ImGui::TextDisabled("Waiting for you to press it. This window comes back afterwards.");
        }
    }

    // The buttons sit on the bottom edge so they do not move as the body
    // text changes length between steps.
    const float buttonRow = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y;
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - buttonRow);
    ImGui::Separator();

    ImGui::Text("Step %d of %d", g_state.step + 1, static_cast<int>(kSteps.size()));
    ImGui::SameLine(0.0f, 24.0f);

    if (g_state.step > 0)
    {
        if (ImGui::Button("Back", ImVec2(110, 32)))
        {
            armStep(g_state.step - 1);
        }
        ImGui::SameLine();
    }

    const bool last = g_state.step + 1 >= static_cast<int>(kSteps.size());
    if (ImGui::Button(last ? "Finish" : "Next", ImVec2(110, 32)))
    {
        if (last)
        {
            finishTour();
            closeAndHide();
        }
        else
        {
            armStep(g_state.step + 1);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Close", ImVec2(110, 32)))
    {
        // Closing is not finishing: the tour is still offered next launch,
        // from where they left off. Only Finish puts it away for good.
        markSeen();
        closeAndHide();
    }
}

void drawWhatsNew()
{
    const KaiwaPalette &palette = kaiwaTheme();

    ImGui::SetWindowFontScale(0.62f);
    ImGui::TextColored(palette.accentText, "What's new in KaiwaLens %s", KAIWA_VERSION);
    ImGui::SetWindowFontScale(0.5f);
    ImGui::Spacing();

    const float buttonRow = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().WindowPadding.y;
    ImGui::BeginChild("##notes", ImVec2(0, ImGui::GetWindowHeight() - ImGui::GetCursorPosY() - buttonRow), false);
    if (g_state.notes.empty())
    {
        // Updated, but nothing written down for the versions in between.
        // Say that rather than showing an empty panel that reads as broken.
        ImGui::TextWrapped("This build has no release notes. Everything that changed is in RELEASE-NOTES.md "
                           "alongside the application.");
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
    if (ImGui::Button("Continue", ImVec2(140, 32)))
    {
        closeAndHide();
    }
    ImGui::SameLine();
    if (ImGui::Button("Show me around", ImVec2(160, 32)))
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
        showTour();
        // Resume where they stopped. A tour that restarts from page one
        // every launch is a tour nobody finishes.
        armStep(std::clamp(settings.getInt(kKeyTourStep, 0), 0, static_cast<int>(kSteps.size()) - 1));
        LOG_INFO("Welcome: first run, tour from step {}\n", g_state.step + 1);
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
    g_state.screen = Screen::Tour;
    g_state.done.fill(false);
    armStep(0);
    markSeen();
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

void noteMode(KaiwaMode mode)
{
    if (g_state.awaited != KaiwaMode::Idle && mode == g_state.awaited)
    {
        g_state.awaitedSeen = true;
    }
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

    // Distinct ImGui identities: two panels that share a name share one
    // window's state, which is the defect UI-IMGUI-005 names and which this
    // shell has already been bitten by once.
    const char *title =
        g_state.screen == Screen::Tour ? "Welcome to KaiwaLens###KaiwaLensWelcome" : "What's new###KaiwaLensWelcome";
    ImGui::Begin(title, nullptr, flags);
    if (g_state.screen == Screen::Tour)
    {
        drawTour();
    }
    else
    {
        drawWhatsNew();
    }
    ImGui::End();
    ImGui::SetWindowFontScale(1.0f);
}

} // namespace KaiwaUI::Welcome
