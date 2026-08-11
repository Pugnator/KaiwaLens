/**
 * @file first_run_window.cc
 * @brief First-run dictionary setup (issue #311).
 *
 * The corpus is downloaded, not shipped. That is deliberate: JMdict, KANJIDIC2,
 * KanjiVG, Tatoeba and UniDic carry CC BY-SA / CC BY / GPL-family terms that the
 * application's own MIT licence does not cover, and a prebuilt corpus.db3 is
 * very likely a derivative work (see THIRD-PARTY-NOTICES.md and #292).
 *
 * Before this existed, a fresh install opened a working overlay on top of an
 * empty database: every lookup threw internally, was swallowed, and returned
 * nothing. The only hint was one line on the installer's final page, which is
 * gone the moment it is dismissed. To a new user that is indistinguishable from
 * broken software.
 *
 * This screen appears when the corpus is missing, states what will be
 * downloaded and roughly how large it is, shows the data licences for
 * acceptance, and then reuses the existing update machinery for the download so
 * there is exactly one implementation of that.
 */

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>

#include <optional>
#include <string>
#include <vector>

#include "kaiwa_app.hpp"
#include "kaiwalens.hpp"
#include "settings/manager.hpp"

namespace
{
struct DataSource
{
    const char *name;
    const char *licence;
};

// Kept in step with THIRD-PARTY-NOTICES.md and the Settings licence panel.
// EDRDG asks that applications using JMdict and KANJIDIC acknowledge them
// visibly; this is the point at which the user actually agrees to the terms.
constexpr DataSource kSources[] = {
    {"JMdict / JMnedict", "CC BY-SA 4.0 - Electronic Dictionary Research and Development Group"},
    {"KANJIDIC2", "CC BY-SA 4.0 - EDRDG"},
    {"KanjiVG", "CC BY-SA 3.0 - Ulrich Apel"},
    {"Tatoeba example sentences", "CC BY 2.0 FR - Tatoeba contributors"},
    // BSD-3-Clause arm (#292): the data is read, no UniDic code is linked.
    {"UniDic", "BSD-3-Clause - NINJAL"},
    {"Japanese WordNet", "see upstream licence"},
};

bool g_licenceAccepted = false;
bool g_downloadStarted = false;
bool g_dismissed = false;
std::string g_status;

/// True when the corpus has no usable content yet.
///
/// Deliberately checks JMdict specifically rather than "is the file present":
/// #312 showed that a wrong path produces an empty database that exists, so
/// file presence proves nothing about whether lookups will work.
///
/// Cached, because firstRunSetupNeeded() below is evaluated by the render
/// loop on every frame (main.cc) and the underlying check opens its own
/// read-only connection to a corpus that may be approaching a gigabyte.
/// Uncached this cost ~48 ms per frame and capped the whole application near
/// 20 fps while idle — the app looked hung, and the snippet worker's queries
/// were starved by the render thread reopening the same database 35 times a
/// second.
///
/// The answer only changes when a dictionary update installs JMdict, which
/// the application performs itself, so invalidation has exactly one trigger
/// (invalidateCorpusStateCache) rather than needing to be polled for.
std::optional<bool> g_corpusEmptyCache;

bool corpusIsEmpty()
{
    if (!g_corpusEmptyCache.has_value())
    {
        g_corpusEmptyCache = DictManagement::isJmDictEmpty();
    }
    return *g_corpusEmptyCache;
}

/// Dictionaries the setup screen promises, and must therefore verify (#318).
///
/// Checking JMdict alone was not enough: a run that installed JMdict and
/// skipped everything else reported "Dictionaries are ready". updateDatabases()
/// also returns true when a dictionary is skipped, so the result flag cannot
/// distinguish "installed everything" from "installed one thing" — the state
/// has to be read back per dictionary.
std::vector<std::string> missingDictionaries()
{
    // Called after an update run, deliberately re-reading the corpus, so this
    // is also the moment the cached answer above stops being trustworthy.
    g_corpusEmptyCache.reset();

    std::vector<std::string> missing;
    if (DictManagement::isJmDictEmpty())
    {
        missing.emplace_back("JMdict (words)");
    }
    if (DictManagement::isKanjiEmpty())
    {
        missing.emplace_back("KANJIDIC (kanji)");
    }
    if (DictManagement::isUniDicEmpty())
    {
        missing.emplace_back("UniDic (word segmentation)");
    }
    return missing;
}
} // namespace

bool firstRunSetupNeeded()
{
    if (g_dismissed)
    {
        return false;
    }
    return corpusIsEmpty();
}

void invalidateCorpusStateCache()
{
    g_corpusEmptyCache.reset();
}

void drawKaiwa_firstRunWindow()
{
    auto &settings = Settings::SettingsManager::get();
    if (!g_licenceAccepted)
    {
        g_licenceAccepted = settings.isDictionaryLicenceAccepted();
    }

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
    glfwSetWindowOpacity(overlayWindow, 0.95f);

    {
        int fbW = 0, fbH = 0, wW = 0, wH = 0;
        glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
        glfwGetWindowSize(overlayWindow, &wW, &wH);
        if (fbW <= 0 || fbH <= 0 || wW <= 0 || wH <= 0)
        {
            return;
        }
    }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    ImGui::Begin("KaiwaLens setup", nullptr, kFlags);

    ImGui::TextUnformatted("Welcome to KaiwaLens");
    ImGui::Separator();
    ImGui::Spacing();

    DictionaryUpdateView updateView = getDictionaryUpdateView();

    if (!g_downloadStarted && !updateView.running)
    {
        ImGui::TextWrapped("KaiwaLens needs its Japanese dictionaries before it can look anything up. "
                           "They are not bundled with the installer: the data is contributed by volunteers "
                           "under licences of its own, so it is downloaded from the original sources instead.");
        ImGui::Spacing();
        // An honest number matters more than a reassuring one: this is a long
        // download and users who are surprised by it mid-way tend to kill it.
        ImGui::TextWrapped("Expect a few hundred megabytes of download and roughly 800 MB on disk once built. "
                           "This runs once. You can keep using the rest of the application while it works.");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextUnformatted("The data and its licences:");
        ImGui::Spacing();

        if (ImGui::BeginChild("Licences", ImVec2(0, 170), true))
        {
            for (const auto &source : kSources)
            {
                ImGui::Bullet();
                ImGui::SameLine();
                ImGui::TextUnformatted(source.name);
                ImGui::Indent();
                ImGui::TextDisabled("%s", source.licence);
                ImGui::Unindent();
            }
        }
        ImGui::EndChild();

        ImGui::Spacing();
        ImGui::TextWrapped("These terms cover the dictionary data only. KaiwaLens itself is MIT-licensed. "
                           "Full details are in THIRD-PARTY-NOTICES.md, next to the application.");
        ImGui::Spacing();

        bool accepted = g_licenceAccepted;
        if (ImGui::Checkbox("I accept the licences of the dictionary data", &accepted))
        {
            g_licenceAccepted = accepted;
            settings.setDictionaryLicenceAccepted(accepted);
            settings.save();
        }

        ImGui::Spacing();
        if (!g_licenceAccepted)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("Download dictionaries", ImVec2(200, 0)))
        {
            if (startDictionaryUpdate())
            {
                g_downloadStarted = true;
                g_status.clear();
            }
            else
            {
                g_status = "Could not start the download. Check the log for details.";
            }
        }
        if (!g_licenceAccepted)
        {
            ImGui::EndDisabled();
        }

        ImGui::SameLine();
        if (ImGui::Button("Not now", ImVec2(120, 0)))
        {
            // Dismiss for this session only. Nothing is marked as done, because
            // nothing was done — the next launch asks again, and Settings ->
            // Update dictionaries remains available in the meantime.
            g_dismissed = true;
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        }

        if (!g_licenceAccepted)
        {
            ImGui::Spacing();
            ImGui::TextDisabled("Accept the licences above to enable the download.");
        }
    }
    else
    {
        ImGui::TextWrapped("Downloading and building the dictionary corpus. This takes a while; "
                           "the progress below is live.");
        ImGui::Spacing();
        drawDictionaryUpdateContent(false);

        ImGui::Spacing();
        if (updateView.running)
        {
            if (updateView.cancelRequested)
            {
                ImGui::TextDisabled("Cancelling...");
            }
            else if (ImGui::Button("Cancel", ImVec2(120, 0)))
            {
                requestDictionaryUpdateCancel();
            }
        }
        else if (updateView.hasResult)
        {
            // Report what actually happened. A partially built corpus must not
            // present itself as ready, so success is judged by re-reading the
            // dictionary state rather than by trusting the result flag.
            // Two independent checks, deliberately. updateView.complete is
            // what the run reports; missingDictionaries() re-reads the corpus
            // itself. A run can report success and leave nothing usable —
            // that is the whole of #312 — so the screen believes the data,
            // and uses the run's report only to explain what happened.
            const auto missing = missingDictionaries();
            if (updateView.success && updateView.complete && missing.empty())
            {
                ImGui::TextUnformatted("Dictionaries are ready.");
                ImGui::Spacing();
                if (ImGui::Button("Start using KaiwaLens", ImVec2(220, 0)))
                {
                    g_dismissed = true;
                    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
                }
            }
            else
            {
                ImGui::TextWrapped("The dictionaries were not installed completely. %s",
                                   updateView.message.empty() ? "" : updateView.message.c_str());
                if (!missing.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextUnformatted("Still missing:");
                    for (const auto &name : missing)
                    {
                        ImGui::Bullet();
                        ImGui::SameLine();
                        ImGui::TextUnformatted(name.c_str());
                    }
                }
                // What the run itself reported, which names causes the corpus
                // cannot: a dictionary turned off in settings was skipped on
                // purpose and will keep being skipped until it is enabled, so
                // "Retry" alone would not fix it (#318).
                if (!updateView.skipped.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextUnformatted("Skipped during the update:");
                    for (const auto &name : updateView.skipped)
                    {
                        ImGui::Bullet();
                        ImGui::SameLine();
                        ImGui::TextUnformatted(name.c_str());
                    }
                    ImGui::TextDisabled("Dictionaries disabled in Settings are skipped deliberately.");
                }

                ImGui::Spacing();
                ImGui::TextWrapped("Nothing was left half-applied that would look like success: lookups will "
                                   "keep reporting no results until this finishes. You can retry now, or later "
                                   "from Settings -> Update dictionaries.");
                ImGui::Spacing();
                if (ImGui::Button("Retry", ImVec2(120, 0)))
                {
                    g_downloadStarted = startDictionaryUpdate();
                }
                ImGui::SameLine();
                if (ImGui::Button("Close", ImVec2(120, 0)))
                {
                    g_dismissed = true;
                    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
                }
            }
        }
    }

    if (!g_status.empty())
    {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", g_status.c_str());
    }

    ImGui::End();
    ImGui::Render();

    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
