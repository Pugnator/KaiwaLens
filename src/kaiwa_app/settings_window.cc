#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <glfw/glfw3native.h>
#include <algorithm>
#include <atomic>
#include <ctime>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "kaiwa_app.hpp"
#include "kaiwa_theme.hpp"
#include "welcome_window.hpp"
#include "kaiwalens.hpp"
#include "settings/manager.hpp"
#include "kaiwa_snippet.hpp"
#include "ui_text.hpp"
#include "update/model_updater.hpp"
#include "metrics/profiler.hpp"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#endif

namespace
{
struct DictionaryDisplayEntry
{
    std::string name;
    size_t sourceCount;
    bool enabled;
    time_t lastUpdate;
};

std::string formatTimestamp(time_t timestamp)
{
    if (timestamp == 0)
    {
        return "Never";
    }

    std::tm timeInfo{};
#if defined(_WIN32)
    localtime_s(&timeInfo, &timestamp);
#else
    timeInfo = *std::localtime(&timestamp);
#endif
    char buffer[64] = {0};
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &timeInfo) == 0)
    {
        return "Unknown";
    }
    return buffer;
}
} // namespace

void drawKaiwa_settingsWindow()
{
    RECORD_CALL();
    static bool initialized = false;
    static std::vector<DictionaryDisplayEntry> cachedDictionaries;
    static std::string statusMessage;
    static bool lastUpdateResultApplied = false;

    auto refreshDictionaries = []()
    {
        std::vector<DictionaryDisplayEntry> refreshed;
        auto dictionaryNames = Settings::getDictionaryNames();
        refreshed.reserve(dictionaryNames.size());
        for (const auto &name : dictionaryNames)
        {
            DictionaryDisplayEntry entry;
            entry.name = name;
            entry.enabled = Settings::isDictionaryEnabled(name);
            auto urls = Settings::getDictionaryUrls(name);
            entry.sourceCount = urls.size();
            entry.lastUpdate = Settings::getDictionaryLastUpdate(name);
            refreshed.emplace_back(std::move(entry));
        }
        cachedDictionaries = std::move(refreshed);
    };

    if (!initialized)
    {
        refreshDictionaries();
        statusMessage = "Ready.";
        initialized = true;
    }

    DictionaryUpdateView updateView = getDictionaryUpdateView();
    if (!updateView.hasResult)
    {
        lastUpdateResultApplied = false;
    }
    else if (!lastUpdateResultApplied && !updateView.running)
    {
        refreshDictionaries();
        statusMessage = KaiwaUI::Text::tr(updateView.messageKey);
        lastUpdateResultApplied = true;
    }

    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
        centerWindowOnCursorMonitor(overlayWindow, 660, 480);
        glfwRestoreWindow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }
    glfwSetWindowOpacity(overlayWindow, 0.9f);

    // Skip frame if framebuffer is in a transient invalid state
    {
        int fbW = 0, fbH = 0, wW = 0, wH = 0;
        glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
        glfwGetWindowSize(overlayWindow, &wW, &wH);
        if (fbW <= 0 || fbH <= 0 || wW <= 0 || wH <= 0)
        {
            return;
        }
    }

    kaiwaClearToGround();
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kInnerFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    // UI-IMGUI-005: its own id. Settings, the dictionary and the Anki deck
    // browser were all Begin("KaiwaLens"), so ImGui saw one window and gave
    // the three of them one set of per-window state - scroll position, and
    // one "[Window][KaiwaLens]" entry in the settings file. The title bar is
    // hidden here, so the ### suffix changes nothing on screen; it only stops
    // three unrelated screens sharing a slot. Same idiom the word card uses.
    ImGui::Begin("KaiwaLens###KaiwaLensSettings", nullptr, kInnerFlags);

    if (ImGui::BeginChild("SettingsContent", ImGui::GetContentRegionAvail(), false, ImGuiWindowFlags_None))
    {
        ImGui::TextUnformatted("Settings");
        ImGui::Separator();

        // Headed the way this window heads its other sections (Dictionaries,
        // OCR Engine) rather than with the new painter: a settings screen with
        // two competing heading styles reads worse than one with a plain one.
        ImGui::Spacing();
        ImGui::TextUnformatted("Appearance");
        {
            ImGui::SetWindowFontScale(0.5f);
            // Applied on the spot rather than on restart: a theme you cannot
            // see until next launch is a theme nobody picks correctly first
            // time. applyKaiwaTheme only rewrites ImGuiStyle, which is safe
            // between frames.
            int current = (kaiwaThemeMode() == KaiwaThemeMode::Dark) ? 1 : 0;
            ImGui::TextUnformatted("Theme");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(180.0f);
            if (ImGui::Combo("##kaiwa_theme", &current, "Light\0Dark\0"))
            {
                setKaiwaTheme(current == 1 ? KaiwaThemeMode::Dark : KaiwaThemeMode::Light);
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Kotoba Battle keeps its own board colours.");
            ImGui::SetWindowFontScale(1.0f);
        }

        // Resolved once rather than per frame. getMainDatabasePath memoises
        // now, but a display string has no business asking the settings
        // singleton anything sixty times a second.
        static std::string cachedDbPath;
        if (cachedDbPath.empty())
        {
            cachedDbPath = Settings::getMainDatabasePath();
        }
        ImGui::Text("Database path: %s", cachedDbPath.c_str());
        ImGui::Text("Romanization mode: %s", Settings::getRomanizationMode().c_str());

        ImGui::Spacing();
        const PublishedCorpusView corpusView = getPublishedCorpusView();
        const bool anyJobRunning = updateView.running || corpusView.running;
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button("Reload settings"))
        {
            // A pooled card was built under the old settings - which senses
            // to hide, for one - and would keep showing them.
            SnippetProcessor::get().clearPool();
            refreshDictionaries();
            statusMessage = "Settings reloaded.";
        }
        ImGui::SameLine();
        if (anyJobRunning)
        {
            ImGui::BeginDisabled();
        }
        // The ordinary way to get, or refresh, the dictionaries: one
        // published file. What "Update dictionaries" used to mean is now
        // the button beside it, and only when it has been asked for.
        if (ImGui::Button("Download the current corpus"))
        {
            statusMessage = startPublishedCorpusFetch() ? "Downloading the published corpus..."
                                                        : "A dictionary job is already running.";
        }
        if (corpusBuildFromSourceEnabled())
        {
            ImGui::SameLine();
            if (ImGui::Button("Update dictionaries"))
            {
                bool launched = startDictionaryUpdate();
                statusMessage = "Updating dictionaries...";
                if (launched)
                {
                    lastUpdateResultApplied = false;
                }
            }
        }
        if (anyJobRunning)
        {
            ImGui::EndDisabled();
        }
        ImGui::SetWindowFontScale(1.0f);

        // Where the corpus comes from. A checkbox rather than a YAML edit
        // because the case for the source build is one a user discovers at
        // a bad moment - the published corpus is a week behind the JMdict
        // entry they are looking at, or the host is down - and "edit this
        // file by hand" is not an answer at that moment.
        {
            auto &settings = Settings::SettingsManager::get();
            bool fromSource = corpusBuildFromSourceEnabled();
            if (ImGui::Checkbox("Build the dictionaries from their original sources", &fromSource))
            {
                settings.setBool("corpus.build_from_source", fromSource);
                settings.save();
                statusMessage = fromSource ? "The source build is available again. It downloads about 800 MB "
                                             "and takes considerably longer than the published corpus."
                                           : "New installs will download the published corpus.";
            }
            ImGui::TextDisabled("Off: one 280 MB download of the finished corpus. On: about 800 MB of "
                                "source archives, parsed here - slower, and the only way to data newer "
                                "than the last published corpus.");
        }

        // The download reports here, the same way the source build reports
        // through drawDictionaryUpdateContent below.
        if (corpusView.running || corpusView.hasResult)
        {
            ImGui::Spacing();
            if (corpusView.running)
            {
                if (corpusView.percent >= 0)
                {
                    ImGui::ProgressBar(static_cast<float>(corpusView.percent) / 100.0f, ImVec2(-FLT_MIN, 0));
                }
                ImGui::Text("Corpus: %s", corpusView.stage.c_str());
                ImGui::SetWindowFontScale(0.5f);
                if (corpusView.cancelRequested)
                {
                    ImGui::TextDisabled("Cancelling...");
                }
                else if (ImGui::Button("Cancel the corpus download"))
                {
                    requestPublishedCorpusCancel();
                }
                ImGui::SetWindowFontScale(1.0f);
            }
            else if (corpusView.success && corpusView.restartNeeded)
            {
                // Not "installed": it is staged, and goes in at the next
                // start. Saying it is in use from the next lookup would be
                // exactly the kind of claim this download used to make.
                ImGui::TextWrapped("Corpus downloaded and checked. Restart KaiwaLens to start using it.");
                ImGui::SetWindowFontScale(0.5f);
                if (ImGui::Button("Restart now") && !restartKaiwaLens())
                {
                    statusMessage = "Could not restart by itself. Quit from the tray and open KaiwaLens again.";
                }
                ImGui::SetWindowFontScale(1.0f);
            }
            else if (corpusView.success)
            {
                ImGui::TextUnformatted("Corpus installed. It is in use from the next lookup.");
            }
            else if (!corpusView.error.empty())
            {
                ImGui::TextWrapped("Corpus download failed: %s", corpusView.error.c_str());
            }
        }

        ImGui::Spacing();
        if (updateView.running && !updateView.messageKey.empty())
        {
            ImGui::TextWrapped("%s", KaiwaUI::Text::tr(updateView.messageKey));
        }
        else if (!statusMessage.empty())
        {
            ImGui::TextWrapped("%s", statusMessage.c_str());
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        drawDictionaryUpdateContent(false);

        // Segmentation engine (#317/#335). Shown always, not only when
        // something is wrong: which engine produced a segmentation is the
        // first thing a bug report needs, and it was previously invisible.
        {
            const auto engineView = getTokenizerEngineView();
            const auto accentView = getAccentDataView();
            ImGui::Spacing();
            ImGui::Text("Tokenizer engine: %s", engineView.engine.c_str());

            if (accentView.refetchable)
            {
                // One fetch, not two (#342): the forced re-import also
                // retains the MeCab files, so while it is on the table the
                // separate MeCab offer stays hidden.
                ImGui::TextWrapped("Pitch accent marks are not installed. Adding them downloads about 1 GB "
                                   "and takes a few minutes%s.",
                                   engineView.mecabFetchable ? ", and also restores more accurate word splitting" : "");
                ImGui::SetWindowFontScale(0.5f);
                if (ImGui::Button("Re-import UniDic with pitch accent"))
                {
                    startAccentDataRefetch();
                }
                ImGui::SetWindowFontScale(1.0f);
            }
            else if (engineView.mecabFetchable)
            {
                ImGui::TextWrapped("More accurate word splitting is available. It downloads about 1 GB and "
                                   "keeps about 724 MB.");
                ImGui::SetWindowFontScale(0.5f);
                if (ImGui::Button("Download MeCab dictionary"))
                {
                    startMeCabDictionaryFetch();
                }
                ImGui::SetWindowFontScale(1.0f);
            }
            if (engineView.fetching)
            {
                ImGui::TextDisabled("Fetching MeCab dictionary...");
            }
            if (accentView.fetching)
            {
                ImGui::TextDisabled("Adding pitch accent marks...");
            }
            if (!engineView.messageKey.empty())
            {
                ImGui::TextWrapped("%s", KaiwaUI::Text::tr(engineView.messageKey));
            }
            if (!accentView.messageKey.empty())
            {
                ImGui::TextWrapped("%s", KaiwaUI::Text::tr(accentView.messageKey));
            }
        }

        ImGui::Spacing();
        ImGui::TextUnformatted("Dictionaries");
        if (ImGui::BeginTable("DictionariesTable", 4,
                              ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Enabled", ImGuiTableColumnFlags_WidthFixed, 80.0f);
            ImGui::TableSetupColumn("Sources", ImGuiTableColumnFlags_WidthFixed, 80.0f);
            ImGui::TableSetupColumn("Last update");
            ImGui::TableHeadersRow();

            for (auto &entry : cachedDictionaries)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(entry.name.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::PushID(entry.name.c_str());
                if (updateView.running)
                {
                    ImGui::BeginDisabled();
                }
                bool changed = ImGui::Checkbox("##Enabled", &entry.enabled);
                if (updateView.running)
                {
                    ImGui::EndDisabled();
                }
                if (changed)
                {
                    Settings::setDictionaryEnabled(entry.name, entry.enabled);
                    statusMessage = entry.enabled ? (entry.name + " enabled.") : (entry.name + " disabled.");
                }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%zu", entry.sourceCount);
                ImGui::TableSetColumnIndex(3);
                std::string formattedTime = formatTimestamp(entry.lastUpdate);
                ImGui::TextUnformatted(formattedTime.c_str());
            }

            ImGui::EndTable();
        }
        else if (cachedDictionaries.empty())
        {
            ImGui::TextUnformatted("No dictionaries found in configuration.");
        }

        // ── OCR Engine Section ───────────────────────────────────────────
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextUnformatted("OCR Engine");

#ifdef KAIWA_HAS_PADDLEOCR
        {
            auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
            std::string engineName = ocrMgr.engineName();
            bool ready = ocrMgr.isReady();
            std::string statusLabel = ready ? "Ready" : "Not Available";

            ImGui::Text("Engine: %s", engineName.c_str());
            ImGui::Text("Status: %s", statusLabel.c_str());

            auto &sm = Settings::SettingsManager::get();

            // ── Tuneable OCR parameters ──────────────────────────────────
            ImGui::Spacing();
            ImGui::TextUnformatted("Detection & Recognition");

            // Detection threshold  (default 0.3)
            static float detThresh = ocrMgr.detThreshold();
            if (ImGui::SliderFloat("Det threshold", &detThresh, 0.05f, 0.95f, "%.2f"))
            {
                ocrMgr.setDetThreshold(detThresh);
                sm.setFloat("ocr.det_threshold", detThresh);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Minimum confidence for text detection boxes.\n"
                                  "Lower = more detections (may include noise).\n"
                                  "Higher = fewer, more confident detections.");
            }

            // Recognition threshold (default 0.3)
            static float recThresh = ocrMgr.recThreshold();
            if (ImGui::SliderFloat("Rec threshold", &recThresh, 0.05f, 0.95f, "%.2f"))
            {
                ocrMgr.setRecThreshold(recThresh);
                sm.setFloat("ocr.rec_threshold", recThresh);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Minimum confidence for recognized text.\n"
                                  "Lower = accept more uncertain results.\n"
                                  "Higher = only high-confidence text.");
            }

            // Max detection side length (default 960)
            static int maxSide = ocrMgr.maxSide();
            if (ImGui::SliderInt("Max side (px)", &maxSide, 320, 1920))
            {
                ocrMgr.setMaxSide(maxSide);
                sm.setInt("ocr.paddleocr.max_side", maxSide);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Maximum resolution for detection input.\n"
                                  "Higher = better for small text but slower.\n"
                                  "Lower = faster but may miss tiny text.");
            }

            // Inference timeout
            static int timeoutMs = ocrMgr.timeoutMs();
            if (ImGui::SliderInt("Timeout (ms)", &timeoutMs, 1000, 15000))
            {
                ocrMgr.setTimeoutMs(timeoutMs);
                sm.setInt("ocr.timeout_ms", timeoutMs); // persist like the neighbours (#284)
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("Maximum time to wait for a single OCR inference.\n"
                                  "Increase if OCR times out on large captures.");
            }

            // Model paths (read-only)
            ImGui::Spacing();
            ImGui::TextUnformatted("Model paths");
            std::string detPath = sm.getString("ocr.paddleocr.det_model", "models/ppocr/det.onnx");
            std::string recPath = sm.getString("ocr.paddleocr.rec_model", "models/ppocr/rec.onnx");
            std::string dictPath = sm.getString("ocr.paddleocr.rec_dict", "models/ppocr/japan_dict.txt");

            ImGui::Text("Det model: %s", detPath.c_str());
            ImGui::Text("Rec model: %s", recPath.c_str());
            ImGui::Text("Dictionary: %s", dictPath.c_str());

            // ── Runtime model updates (issue #281) ─────────────────────────
            ImGui::Spacing();
            const std::string modelsDir = sm.getRunningProcessDirectory() + "/models/ppocr";
            const std::string installedVersion = Update::installedModelVersion(modelsDir);
            ImGui::Text("Model bundle: %s", installedVersion.empty() ? "(unversioned)" : installedVersion.c_str());

            static std::atomic<bool> modelUpdateRunning{false};
            static std::mutex modelUpdateMutex;
            static std::string modelUpdateStatus;

            // Models are welded to the build (#281). Offering a remote check when
            // no manifest is published would invite the user to wait on a request
            // that cannot succeed, so the button appears only if a URL is set.
            const std::string manifestUrl = sm.getString("ocr.models.manifest_url", "");

            if (manifestUrl.empty())
            {
                ImGui::TextDisabled("Fixed at build time. Install a newer build to change models.");
            }
            else if (modelUpdateRunning.load(std::memory_order_acquire))
            {
                ImGui::TextUnformatted("Checking for model updates...");
            }
            else if (ImGui::Button("Check for model updates"))
            {
                modelUpdateRunning.store(true, std::memory_order_release);
                std::thread(
                    [manifestUrl, modelsDir]()
                    {
                        std::string message;
                        const auto status = Update::updateModels(manifestUrl, modelsDir, message);
                        {
                            std::lock_guard<std::mutex> lock(modelUpdateMutex);
                            modelUpdateStatus = message;
                        }
                        if (status == Update::ModelUpdateStatus::Updated)
                        {
                            Kaiwa::OCR::OCRManager::get().requestEngineReload();
                        }
                        modelUpdateRunning.store(false, std::memory_order_release);
                    })
                    .detach();
            }
            {
                std::lock_guard<std::mutex> lock(modelUpdateMutex);
                if (!modelUpdateStatus.empty())
                {
                    ImGui::TextWrapped("%s", modelUpdateStatus.c_str());
                }
            }
        }
#else
        ImGui::TextUnformatted("Text recognition is not available in this build.");
        ImGui::TextUnformatted("Status: Active (server required)");
#endif

        // ── Hotkeys (#283) ───────────────────────────────────────────────
        ImGui::Spacing();
        if (ImGui::CollapsingHeader("Hotkeys"))
        {
            for (const auto &[combo, description] : activeHotkeys())
            {
                ImGui::Text("%-14s %s", combo.c_str(), KaiwaUI::Text::tr(description));
            }
            ImGui::TextDisabled("Rebind under `hotkeys:` in config.yml (restart to apply).");
        }

        // ── Getting started ──────────────────────────────────────────────
        // Both screens are shown once and then never again by design, which
        // makes them impossible to reread and impossible to check. This is
        // the way back to them.
        ImGui::Spacing();
        if (ImGui::CollapsingHeader("Getting started"))
        {
            if (ImGui::Button("Show me around"))
            {
                KaiwaUI::Welcome::showTour();
                kaiwaCurrentMode.store(KaiwaMode::Welcome, std::memory_order_relaxed);
            }
            ImGui::SameLine();
            if (ImGui::Button("What's new"))
            {
                KaiwaUI::Welcome::showWhatsNew();
                kaiwaCurrentMode.store(KaiwaMode::Welcome, std::memory_order_relaxed);
            }
        }

        // ── Licences & acknowledgements (#292) ───────────────────────────
        // The dictionary data is CC BY-SA / CC BY; EDRDG asks that applications
        // using JMdict and KANJIDIC acknowledge them visibly. This section is
        // that acknowledgement — it is not optional decoration.
        ImGui::Spacing();
        if (ImGui::CollapsingHeader("Licences & acknowledgements"))
        {
            ImGui::TextWrapped("KaiwaLens is MIT-licensed. Its dictionary data is contributed by "
                               "volunteers and carries its own terms:");
            ImGui::Spacing();

            struct DataSource
            {
                const char *name;
                const char *licence;
                const char *url;
            };
            static const DataSource kSources[] = {
                {"JMdict / JMnedict", "CC BY-SA 4.0 — Electronic Dictionary Research and Development Group",
                 "https://www.edrdg.org/"},
                {"KANJIDIC2", "CC BY-SA 4.0 — EDRDG", "https://www.edrdg.org/"},
                // BSD-3-Clause arm, not the copyleft ones: KaiwaLens reads the
                // published data and links no UniDic code (#292).
                {"UniDic", "BSD-3-Clause — NINJAL", "https://clrd.ninjal.ac.jp/unidic/"},
                {"Tatoeba", "CC BY 2.0 FR — Tatoeba contributors", "https://tatoeba.org/"},
                {"KanjiVG", "CC BY-SA 3.0 — Ulrich Apel", "https://kanjivg.tagaini.net/"},
                {"Japanese WordNet", "see upstream licence", "https://bond-lab.github.io/wnja/"},
                {"PP-OCRv5 models", "Apache-2.0 — PaddlePaddle", "https://github.com/PaddlePaddle/PaddleOCR"},
                {"Noto Sans JP", "SIL Open Font License 1.1 — Google", "https://fonts.google.com/noto"},
            };

            for (const auto &source : kSources)
            {
                ImGui::Bullet();
                ImGui::SameLine();
                ImGui::TextUnformatted(source.name);
                ImGui::Indent();
                ImGui::TextDisabled("%s", source.licence);
                ImGui::TextDisabled("%s", source.url);
                ImGui::Unindent();
            }

            ImGui::Spacing();
            ImGui::TextWrapped("Bundled libraries (Dear ImGui, GLFW, SQLite, libcurl, libxml2, "
                               "ONNX Runtime, OpenCV, Lua and others) are listed with their licences "
                               "in THIRD-PARTY-NOTICES.md, shipped alongside the application.");
        }

        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button("Close"))
        {
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            glfwSetWindowOpacity(overlayWindow, 0.0f);
        }
        ImGui::SetWindowFontScale(1.0f);
    }
    ImGui::EndChild();

    ImGui::End();
}
