#include "tour/tour_chapters.hh"
#include "tour/tour_window.hh"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <atomic>
#include <ctime>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "kaiwa_app.hh"
#include "kaiwa/platform/locale.hh"
#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/process.hh"
#include "kaiwa_theme.hh"
#include "welcome_window.hh"
#include "kaiwalens.hh"
#include "settings/manager.hh"
#include "kaiwa_snippet.hh"
#include "ui_text.hh"
#include "update/model_updater.hh"
#include "metrics/profiler.hh"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hh"
#endif
#include "window_show.hh"

namespace ui = KaiwaUI::Text;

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
        return ui::tr("settings.dictionaries.never");
    }

    const std::tm timeInfo = Kaiwa::Platform::Locale::localTime(timestamp);
    char buffer[64] = {0};
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &timeInfo) == 0)
    {
        return ui::tr("settings.dictionaries.unknown");
    }
    return buffer;
}

/// Saves the interface language the learner chose; "" means Windows'.
void saveLanguageChoice(const std::string &code)
{
    auto &settings = Settings::SettingsManager::get();
    settings.setString("ui.language", code);
    settings.save();
}

/// The interface language (spec 024, FR-016): each language named in
/// itself, drafts marked, and an automatic entry that follows Windows.
/// Applied at once, then saved - like the theme, a language you only see
/// after a restart is one nobody picks right first time. The entries'
/// IDs are the codes, so they stay put whatever the list is showing in.
void drawLanguageList()
{
    const std::string chosen = Settings::SettingsManager::get().getString("ui.language", "");
    const std::vector<ui::LanguageInfo> languages = ui::available();
    const auto shownName = [](const ui::LanguageInfo &info)
    { return info.draft ? ui::fill("settings.language.draft", {{"name", info.name}}) : info.name; };

    std::string preview = ui::tr("settings.language.automatic");
    for (const auto &info : languages)
    {
        if (!chosen.empty() && info.code == ui::currentCode())
        {
            preview = shownName(info);
        }
    }
    // As wide as its longest entry: a fixed width cut "Automatic" short in
    // Russian.
    float widest = ImGui::CalcTextSize(ui::tr("settings.language.automatic")).x;
    for (const auto &info : languages)
    {
        widest = (std::max)(widest, ImGui::CalcTextSize(shownName(info).c_str()).x);
    }
    ImGui::SetNextItemWidth(widest + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetFrameHeight());
    if (ImGui::BeginCombo("##kaiwa_language", preview.c_str()))
    {
        const std::string automatic = std::string(ui::tr("settings.language.automatic")) + "###lang_auto";
        if (ImGui::Selectable(automatic.c_str(), chosen.empty()))
        {
            ui::followWindows();
            saveLanguageChoice("");
        }
        for (const auto &info : languages)
        {
            const std::string item = shownName(info) + "###lang_" + info.code;
            if (ImGui::Selectable(item.c_str(), !chosen.empty() && info.code == ui::currentCode()) &&
                ui::setLanguage(info.code))
            {
                saveLanguageChoice(info.code);
            }
        }
        ImGui::EndCombo();
    }
}
} // namespace

/// A text setting, saved when its field loses focus rather than per
/// keystroke: a half-typed deck name or address is not a setting.
/// @p allowEmpty: empty is a value (it switches the translator off);
/// otherwise an emptied field keeps what was saved.
static void drawTextSetting(const char *labelKey, const char *key, const char *fallback, bool allowEmpty)
{
    RECORD_CALL();
    auto &settings = Settings::SettingsManager::get();
    // The text being edited, read from Settings once.
    static std::unordered_map<std::string, std::string> editing;
    auto [it, fresh] = editing.try_emplace(key);
    if (fresh)
    {
        it->second = settings.getString(key, fallback);
    }
    ImGui::SetNextItemWidth(220.0f);
    ImGui::InputText(ui::label(labelKey), &it->second);
    if (ImGui::IsItemDeactivatedAfterEdit() && (allowEmpty || !it->second.empty()))
    {
        settings.setString(key, it->second);
        settings.save();
    }
}

void drawKaiwa_settingsWindow()
{
    RECORD_CALL();
    static bool initialized = false;
    static std::vector<DictionaryDisplayEntry> cachedDictionaries;
    // The status line as a phrase key and the one value it may carry, put
    // together when drawn, so it follows a change of language (spec 024).
    static std::string statusKey;
    static std::string statusValue;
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
        statusKey = ui::key("settings.status.ready");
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
        statusKey = updateView.messageKey;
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
        restoreAndShow(overlayWindow);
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
    ImGui::Begin(ui::label("settings.title", "KaiwaLensSettings"), nullptr, kInnerFlags);

    if (ImGui::BeginChild("SettingsContent", ImGui::GetContentRegionAvail(), ImGuiChildFlags_None,
                          ImGuiWindowFlags_None))
    {
        ImGui::TextUnformatted(ui::tr("settings.heading"));
        // The version, where a screenshot of Settings catches it: a bug
        // report then carries it without the reporter being asked to hover
        // over the tray (spec 017 T023).
        {
            const std::string version = ui::fill("settings.version", {{"version", KAIWA_VERSION}});
            const float right = ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(version.c_str()).x;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX(), right));
            ImGui::TextDisabled("%s", version.c_str());
        }
        ImGui::Separator();

        // Headed the way this window heads its other sections (Dictionaries,
        // OCR Engine) rather than with the new painter: a settings screen with
        // two competing heading styles reads worse than one with a plain one.
        ImGui::Spacing();
        ImGui::TextUnformatted(ui::tr("settings.appearance"));
        {
            ImGui::SetWindowFontScale(0.5f);
            // Applied on the spot rather than on restart: a theme you cannot
            // see until next launch is a theme nobody picks correctly first
            // time. applyKaiwaTheme only rewrites ImGuiStyle, which is safe
            // between frames.
            int current = (kaiwaThemeMode() == KaiwaThemeMode::Dark) ? 1 : 0;
            ImGui::TextUnformatted(ui::tr("settings.theme"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(180.0f);
            const char *themes[] = {ui::tr("settings.theme.light"), ui::tr("settings.theme.dark")};
            if (ImGui::Combo("##kaiwa_theme", &current, themes, 2))
            {
                setKaiwaTheme(current == 1 ? KaiwaThemeMode::Dark : KaiwaThemeMode::Light);
            }

            ImGui::TextUnformatted(ui::tr("settings.language"));
            ImGui::SameLine();
            drawLanguageList();
            if (ui::currentCode() != "en")
            {
                kaiwaHint(ui::tr("settings.language.content_note"));
            }
            ImGui::SetWindowFontScale(1.0f);
        }

        // The reading strip's colours (spec 022, FR-004): after how many
        // different days a word counts as learning, and as known. Known
        // always needs more days than learning; each is saved on change,
        // and Watch uses them from the next line it builds.
        ImGui::Spacing();
        ImGui::TextUnformatted(ui::tr("settings.strip"));
        {
            ImGui::SetWindowFontScale(0.5f);
            auto &settings = Settings::SettingsManager::get();
            int learningDays = settings.getInt("strip.familiarity.learning_days", 2);
            int knownDays = settings.getInt("strip.familiarity.known_days", 5);
            // The switch the 0.40.32 notes sent learners here for (spec 023
            // FR-025, #388). Watch re-reads it on its capture tick, so it
            // takes effect without leaving Watch.
            bool stripOn = settings.getBool("strip.enabled", true);
            if (ImGui::Checkbox(ui::label("settings.strip.enabled"), &stripOn))
            {
                settings.setBool("strip.enabled", stripOn);
                settings.save();
            }
            kaiwaHint(ui::tr("settings.strip.hint"));
            ImGui::SetNextItemWidth(160.0f);
            if (ImGui::InputInt(ui::label("settings.strip.learning_days"), &learningDays))
            {
                learningDays = std::clamp(learningDays, 1, 364);
                settings.setInt("strip.familiarity.learning_days", learningDays);
                if (knownDays <= learningDays)
                {
                    settings.setInt("strip.familiarity.known_days", learningDays + 1);
                }
                settings.save();
            }
            ImGui::SetNextItemWidth(160.0f);
            if (ImGui::InputInt(ui::label("settings.strip.known_days"), &knownDays))
            {
                knownDays = std::clamp(knownDays, 2, 365);
                settings.setInt("strip.familiarity.known_days", knownDays);
                if (learningDays >= knownDays)
                {
                    settings.setInt("strip.familiarity.learning_days", knownDays - 1);
                }
                settings.save();
            }
            // An external translator, off unless an address is set: with
            // none, no line is sent anywhere (FR-009).
            kaiwaHint(ui::tr("settings.strip.translator.hint"));
            drawTextSetting(ui::key("settings.strip.translator_endpoint"), "strip.translator.endpoint", "", true);
            drawTextSetting(ui::key("settings.strip.translator_name"), "strip.translator.name", "", true);
            ImGui::SetWindowFontScale(1.0f);
        }

        // Where the card's Save puts a word (spec 022, US3): an Anki deck,
        // made if missing, and a note type that must exist. Saved when the
        // field loses focus, not per keystroke: a half-typed deck name is
        // not a setting.
        ImGui::Spacing();
        ImGui::TextUnformatted(ui::tr("settings.flashcards"));
        {
            ImGui::SetWindowFontScale(0.5f);
            kaiwaHint(ui::tr("settings.flashcards.hint"));
            drawTextSetting(ui::key("settings.flashcards.deck"), "anki.save.deck", "KaiwaLens", false);
            drawTextSetting(ui::key("settings.flashcards.note_type"), "anki.save.model", "Basic", false);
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
        // A table, not "Label: %s": the pairs line up in any language and
        // the translator owns the label (spec 024, research R17 F2).
        if (ImGui::BeginTable("##paths", 2, ImGuiTableFlags_SizingFixedFit))
        {
            kaiwaLabelValue(ui::tr("settings.database_path"), cachedDbPath);
            kaiwaLabelValue(ui::tr("settings.romanization"), Settings::getRomanizationMode());
            ImGui::EndTable();
        }

        ImGui::Spacing();
        const PublishedCorpusView corpusView = getPublishedCorpusView();
        const bool anyJobRunning = updateView.running || corpusView.running;
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button(ui::label("settings.reload")))
        {
            // A pooled card was built under the old settings - which senses
            // to hide, for one - and would keep showing them.
            SnippetProcessor::get().clearPool();
            refreshDictionaries();
            statusKey = ui::key("settings.status.reloaded");
        }
        ImGui::SameLine();
        if (anyJobRunning)
        {
            ImGui::BeginDisabled();
        }
        // The ordinary way to get, or refresh, the dictionaries: one
        // published file. What "Update dictionaries" used to mean is now
        // the button beside it, and only when it has been asked for.
        if (ImGui::Button(ui::label("settings.download_dictionaries")))
        {
            statusKey = startPublishedCorpusFetch() ? ui::key("settings.status.downloading")
                                                    : ui::key("settings.status.job_running");
        }
        if (corpusBuildFromSourceEnabled())
        {
            ImGui::SameLine();
            if (ImGui::Button(ui::label("settings.update_dictionaries")))
            {
                bool launched = startDictionaryUpdate();
                statusKey = ui::key("settings.status.updating");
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
            if (ImGui::Checkbox(ui::label("settings.build_from_source"), &fromSource))
            {
                settings.setBool("corpus.build_from_source", fromSource);
                settings.save();
                statusKey = fromSource ? ui::key("settings.status.source_build_on")
                                       : ui::key("settings.status.source_build_off");
            }
            kaiwaHint(ui::tr("settings.build_from_source.hint"));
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
                // The stage is a token the download reports; its sentence is
                // the one the setup screen shows (research R17 F11).
                const std::string stageKey = ui::keyFor("update.corpus.", corpusView.stage);
                ImGui::TextUnformatted(!corpusView.stage.empty() && ui::has(stageKey) ? ui::tr(stageKey)
                                                                                      : ui::tr("setup.stage.default"));
                ImGui::SetWindowFontScale(0.5f);
                if (corpusView.cancelRequested)
                {
                    ImGui::TextDisabled("%s", ui::tr("settings.cancelling"));
                }
                else if (ImGui::Button(ui::label("settings.cancel_download")))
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
                ImGui::TextWrapped("%s", ui::tr("settings.downloaded"));
                ImGui::SetWindowFontScale(0.5f);
                if (ImGui::Button(ui::label("settings.restart_now")) && !restartKaiwaLens())
                {
                    statusKey = ui::key("settings.status.restart_failed");
                }
                ImGui::SetWindowFontScale(1.0f);
            }
            else if (corpusView.success)
            {
                ImGui::TextUnformatted(ui::tr("settings.installed"));
            }
            else if (!corpusView.error.empty())
            {
                ImGui::TextWrapped("%s", ui::fill("settings.download_failed", {{"detail", corpusView.error}}).c_str());
            }
        }

        ImGui::Spacing();
        if (updateView.running && !updateView.messageKey.empty())
        {
            ImGui::TextWrapped("%s", ui::tr(updateView.messageKey));
        }
        else if (!statusKey.empty())
        {
            ImGui::TextWrapped("%s", ui::fill(statusKey, {{"name", statusValue}}).c_str());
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
            // The engine is reported as a token ("maxmatch", "mecab"); the
            // learner reads what it means for them (constitution IV).
            ImGui::TextUnformatted(
                ui::fill("settings.engine", {{"engine", ui::term("settings.engine.", engineView.engine)}}).c_str());

            if (accentView.refetchable)
            {
                // One fetch, not two (#342): the forced re-import also
                // retains the MeCab files, so while it is on the table the
                // separate MeCab offer stays hidden.
                // Two whole sentences, not one with a clause spliced in (F9).
                ImGui::TextWrapped("%s", engineView.mecabFetchable ? ui::tr("settings.accent.missing_with_splitting")
                                                                   : ui::tr("settings.accent.missing"));
                ImGui::SetWindowFontScale(0.5f);
                if (ImGui::Button(ui::label("settings.accent.add")))
                {
                    startAccentDataRefetch();
                }
                ImGui::SetWindowFontScale(1.0f);
            }
            else if (engineView.mecabFetchable)
            {
                ImGui::TextWrapped("%s", ui::tr("settings.splitting.available"));
                ImGui::SetWindowFontScale(0.5f);
                if (ImGui::Button(ui::label("settings.splitting.download")))
                {
                    startMeCabDictionaryFetch();
                }
                ImGui::SetWindowFontScale(1.0f);
            }
            if (engineView.fetching)
            {
                ImGui::TextDisabled("%s", ui::tr("settings.splitting.downloading"));
            }
            if (accentView.fetching)
            {
                ImGui::TextDisabled("%s", ui::tr("settings.accent.adding"));
            }
            if (!engineView.messageKey.empty())
            {
                ImGui::TextWrapped("%s", ui::tr(engineView.messageKey));
            }
            if (!accentView.messageKey.empty())
            {
                ImGui::TextWrapped("%s", ui::tr(accentView.messageKey));
            }
        }

        ImGui::Spacing();
        ImGui::TextUnformatted(ui::tr("settings.dictionaries"));
        if (ImGui::BeginTable("DictionariesTable", 4,
                              ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        {
            // No fixed widths: the headers size the columns, in whatever
            // language they are in (spec 024, FR-009).
            ImGui::TableSetupColumn(ui::tr("settings.dictionaries.name"));
            ImGui::TableSetupColumn(ui::tr("settings.dictionaries.enabled"), ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn(ui::tr("settings.dictionaries.sources"), ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn(ui::tr("settings.dictionaries.last_update"));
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
                    statusKey = entry.enabled ? ui::key("settings.status.dictionary_on")
                                              : ui::key("settings.status.dictionary_off");
                    statusValue = entry.name;
                }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(ui::number(static_cast<long long>(entry.sourceCount)).c_str());
                ImGui::TableSetColumnIndex(3);
                std::string formattedTime = formatTimestamp(entry.lastUpdate);
                ImGui::TextUnformatted(formattedTime.c_str());
            }

            ImGui::EndTable();
        }
        else if (cachedDictionaries.empty())
        {
            ImGui::TextUnformatted(ui::tr("settings.dictionaries.none"));
        }

        // ── OCR Engine Section ───────────────────────────────────────────
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextUnformatted(ui::tr("settings.recognition"));

#ifdef KAIWA_HAS_PADDLEOCR
        {
            auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
            std::string engineName = ocrMgr.engineName();
            bool ready = ocrMgr.isReady();
            if (ImGui::BeginTable("##recognition", 2, ImGuiTableFlags_SizingFixedFit))
            {
                kaiwaLabelValue(ui::tr("settings.recognition.engine"), engineName);
                kaiwaLabelValue(ui::tr("settings.recognition.status"),
                                ready ? ui::tr("settings.recognition.ready")
                                      : ui::tr("settings.recognition.unavailable"));
                ImGui::EndTable();
            }

            auto &sm = Settings::SettingsManager::get();

            // The page's own furigana, read as lines of their own. Hidden by
            // default; the owner asked for it to stay switchable for now.
            bool hideFurigana = sm.getBool("ocr.hide_printed_furigana", true);
            if (ImGui::Checkbox(ui::label("settings.recognition.hide_furigana"), &hideFurigana))
            {
                sm.setBool("ocr.hide_printed_furigana", hideFurigana);
                sm.save();
            }
            kaiwaHint(ui::tr("settings.recognition.hide_furigana.hint"));

            // ── Tuneable OCR parameters ──────────────────────────────────
            ImGui::Spacing();
            ImGui::TextUnformatted(ui::tr("settings.recognition.tuning"));

            // Detection threshold  (default 0.3)
            static float detThresh = ocrMgr.detThreshold();
            if (ImGui::SliderFloat(ui::label("settings.recognition.det_threshold"), &detThresh, 0.05f, 0.95f, "%.2f"))
            {
                ocrMgr.setDetThreshold(detThresh);
                sm.setFloat("ocr.det_threshold", detThresh);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", ui::tr("settings.recognition.det_threshold.tip"));
            }

            // Recognition threshold (default 0.3)
            static float recThresh = ocrMgr.recThreshold();
            if (ImGui::SliderFloat(ui::label("settings.recognition.rec_threshold"), &recThresh, 0.05f, 0.95f, "%.2f"))
            {
                ocrMgr.setRecThreshold(recThresh);
                sm.setFloat("ocr.rec_threshold", recThresh);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", ui::tr("settings.recognition.rec_threshold.tip"));
            }

            // Max detection side length (default 960)
            static int maxSide = ocrMgr.maxSide();
            if (ImGui::SliderInt(ui::label("settings.recognition.max_side"), &maxSide, 320, 1920))
            {
                ocrMgr.setMaxSide(maxSide);
                sm.setInt("ocr.paddleocr.max_side", maxSide);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", ui::tr("settings.recognition.max_side.tip"));
            }

            // Inference timeout
            static int timeoutMs = ocrMgr.timeoutMs();
            if (ImGui::SliderInt(ui::label("settings.recognition.timeout"), &timeoutMs, 1000, 15000))
            {
                ocrMgr.setTimeoutMs(timeoutMs);
                sm.setInt("ocr.timeout_ms", timeoutMs); // persist like the neighbours (#284)
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", ui::tr("settings.recognition.timeout.tip"));
            }

            // Model paths (read-only)
            ImGui::Spacing();
            ImGui::TextUnformatted(ui::tr("settings.recognition.models"));
            std::string detPath = sm.getString("ocr.paddleocr.det_model", "models/ppocr/det.onnx");
            std::string recPath = sm.getString("ocr.paddleocr.rec_model", "models/ppocr/rec.onnx");
            std::string dictPath = sm.getString("ocr.paddleocr.rec_dict", "models/ppocr/japan_dict.txt");

            if (ImGui::BeginTable("##models", 2, ImGuiTableFlags_SizingFixedFit))
            {
                kaiwaLabelValue(ui::tr("settings.recognition.det_model"), detPath);
                kaiwaLabelValue(ui::tr("settings.recognition.rec_model"), recPath);
                kaiwaLabelValue(ui::tr("settings.recognition.char_list"), dictPath);
                ImGui::EndTable();
            }

            // ── Runtime model updates (issue #281) ─────────────────────────
            ImGui::Spacing();
            const std::string modelsDir = Settings::getModelsDir() + "/ppocr";
            std::string installedVersion = Update::installedModelVersion(modelsDir);
            if (installedVersion.empty())
            {
                // Nothing downloaded: the bundle the program shipped with,
                // which an installed copy keeps apart from its downloads.
                installedVersion = Update::installedModelVersion(Settings::getResourcesDir() + "/models/ppocr");
            }
            ImGui::TextUnformatted(
                ui::fill("settings.recognition.bundle",
                         {{"version", installedVersion.empty() ? std::string(ui::tr("settings.recognition.unversioned"))
                                                               : installedVersion}})
                    .c_str());

            static std::atomic<bool> modelUpdateRunning{false};
            static std::mutex modelUpdateMutex;
            static std::string modelUpdateStatus;

            // Models are welded to the build (#281). Offering a remote check when
            // no manifest is published would invite the user to wait on a request
            // that cannot succeed, so the button appears only if a URL is set.
            const std::string manifestUrl = sm.getString("ocr.models.manifest_url", "");

            if (manifestUrl.empty())
            {
                kaiwaHint(ui::tr("settings.recognition.models_fixed"));
            }
            else if (modelUpdateRunning.load(std::memory_order_acquire))
            {
                ImGui::TextUnformatted(ui::tr("settings.recognition.checking_models"));
            }
            else if (ImGui::Button(ui::label("settings.recognition.check_models")))
            {
                modelUpdateRunning.store(true, std::memory_order_release);
                std::thread(
                    [manifestUrl, modelsDir]()
                    {
                        std::string message;
                        auto status = Update::ModelUpdateStatus::DownloadFailed;
                        try
                        {
                            status = Update::updateModels(manifestUrl, modelsDir, message);
                        }
                        catch (const std::exception &e)
                        {
                            message = ui::fill("settings.recognition.update_failed", {{"detail", e.what()}});
                        }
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
        ImGui::TextUnformatted(ui::tr("settings.recognition.not_built"));
#endif

        // ── Where your files are (spec 027 FR-014, T017) ────────────────
        // Nothing the program writes is beside it any more, so the learner
        // is told where it went: to back it up, to attach a log to a
        // report, or to find a crash dump.
        ImGui::Spacing();
        if (ImGui::CollapsingHeader(ui::label("settings.folders")))
        {
            using Kaiwa::Platform::LocationRole;
            namespace Locations = Kaiwa::Platform::Locations;
            const std::string logs = Locations::get(LocationRole::State).string();
            if (ImGui::BeginTable("##folders", 2, ImGuiTableFlags_SizingFixedFit))
            {
                kaiwaLabelValue(ui::tr("settings.folders.settings"), Locations::get(LocationRole::Config).string());
                kaiwaLabelValue(ui::tr("settings.folders.data"), Locations::get(LocationRole::Data).string());
                kaiwaLabelValue(ui::tr("settings.folders.logs"), logs);
                kaiwaLabelValue(ui::tr("settings.folders.crash_dumps"),
                                Locations::get(LocationRole::CrashDumps).string());
                // On the Mac that folder is the system's (spec 028 T037):
                // macOS writes crash reports, KaiwaLens writes none.
                if (Kaiwa::Platform::session().system == Kaiwa::Platform::System::MacOS)
                {
                    ImGui::SetItemTooltip("%s", ui::tr("settings.folders.crash_dumps_macos_tip"));
                }
                ImGui::EndTable();
            }
            if (ImGui::Button(ui::label("settings.folders.open_logs")))
            {
                (void)Kaiwa::Platform::Process::openFolder(logs); // a failure is logged
            }
        }

        // ── Hotkeys (#283) ───────────────────────────────────────────────
        ImGui::Spacing();
        if (ImGui::CollapsingHeader(ui::label("settings.hotkeys")))
        {
            // A table, not "%-14s" padding: that only lined up in a
            // fixed-width font, in English (spec 024, research R17 F14).
            if (ImGui::BeginTable("##hotkeys", 2, ImGuiTableFlags_SizingFixedFit))
            {
                for (const auto &[combo, description] : activeHotkeys())
                {
                    kaiwaLabelValue(combo.c_str(), ui::tr(description));
                }
                ImGui::EndTable();
            }
            kaiwaHint(ui::tr("settings.hotkeys.rebind"));
        }

        // ── Getting started ──────────────────────────────────────────────
        // Both screens are shown once and then never again by design, which
        // makes them impossible to reread and impossible to check. This is
        // the way back to them.
        ImGui::Spacing();
        if (ImGui::CollapsingHeader(ui::label("settings.getting_started")))
        {
            // The tour takes this window; Settings is left (spec 031 TD-1).
            if (ImGui::Button(ui::label("settings.show_tour")))
            {
                Tour::Window::startWhereLeft();
            }
            ImGui::SameLine();
            if (ImGui::Button(ui::label("settings.whats_new")))
            {
                KaiwaUI::Welcome::showWhatsNew();
                kaiwaCurrentMode.store(KaiwaMode::Welcome, std::memory_order_relaxed);
            }
            // Each chapter of the tour, where the learner is in it, and the
            // way into it (spec 031 FR-016).
            if (ImGui::BeginTable("##tour_chapters", 3, ImGuiTableFlags_SizingFixedFit))
            {
                for (const Tour::Chapter &chapter : Tour::pretendScript())
                {
                    const char *key = Tour::chapterKey(chapter.id);
                    const Tour::ChapterState state = Tour::stateFromString(
                        Settings::SettingsManager::get().getString(std::string("tour.") + key, "not_started"));
                    ImGui::PushID(key);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(ui::tr(chapter.title.c_str()));
                    ImGui::TableNextColumn();
                    switch (state.status)
                    {
                    case Tour::ChapterStatus::NotStarted:
                        ImGui::TextDisabled("%s", ui::tr("settings.tour.not_started"));
                        break;
                    case Tour::ChapterStatus::InProgress:
                        ImGui::TextDisabled(
                            "%s", ui::fill("settings.tour.in_progress",
                                           {{"index", ui::number(static_cast<long long>(state.step) + 1)},
                                            {"count", ui::number(static_cast<long long>(chapter.steps.size()))}})
                                      .c_str());
                        break;
                    case Tour::ChapterStatus::Done:
                        ImGui::TextDisabled("%s", ui::tr("settings.tour.done"));
                        break;
                    case Tour::ChapterStatus::Skipped:
                        ImGui::TextDisabled("%s", ui::tr("settings.tour.skipped"));
                        break;
                    }
                    ImGui::TableNextColumn();
                    if (ImGui::SmallButton(ui::label("settings.tour.open")))
                    {
                        Tour::Window::start(chapter.id);
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }

        // ── Licences & acknowledgements (#292) ───────────────────────────
        // The dictionary data is CC BY-SA / CC BY; EDRDG asks that applications
        // using JMdict and KANJIDIC acknowledge them visibly. This section is
        // that acknowledgement — it is not optional decoration.
        ImGui::Spacing();
        if (ImGui::CollapsingHeader(ui::label("settings.licences")))
        {
            ImGui::TextWrapped("%s", ui::tr("settings.licences.intro"));
            ImGui::Spacing();

            /// name and licence are phrase keys; the address is an address.
            struct DataSource
            {
                const char *name;
                const char *licence;
                const char *url;
            };
            static const DataSource kSources[] = {
                {ui::key("setup.source.jmdict"), ui::key("setup.licence.jmdict"), "https://www.edrdg.org/"},
                {ui::key("setup.source.kanjidic"), ui::key("setup.licence.kanjidic"), "https://www.edrdg.org/"},
                // BSD-3-Clause arm, not the copyleft ones: KaiwaLens reads the
                // published data and links no UniDic code (#292).
                {ui::key("setup.source.unidic"), ui::key("setup.licence.unidic"), "https://clrd.ninjal.ac.jp/unidic/"},
                {ui::key("setup.source.tatoeba"), ui::key("setup.licence.tatoeba"), "https://tatoeba.org/"},
                {ui::key("setup.source.kanjivg"), ui::key("setup.licence.kanjivg"), "https://kanjivg.tagaini.net/"},
                {ui::key("setup.source.wordnet"), ui::key("setup.licence.wordnet"), "https://bond-lab.github.io/wnja/"},
                {ui::key("settings.source.models"), ui::key("settings.licence.models"),
                 "https://github.com/PaddlePaddle/PaddleOCR"},
                {ui::key("settings.source.font"), ui::key("settings.licence.font"), "https://fonts.google.com/noto"},
            };

            for (const auto &source : kSources)
            {
                ImGui::Bullet();
                ImGui::SameLine();
                ImGui::TextUnformatted(ui::tr(source.name));
                ImGui::Indent();
                ImGui::TextDisabled("%s", ui::tr(source.licence));
                ImGui::TextDisabled("%s", source.url);
                ImGui::Unindent();
            }

            ImGui::Spacing();
            ImGui::TextWrapped("%s", ui::tr("settings.licences.libraries"));
        }

        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button(ui::label("settings.close")))
        {
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            glfwSetWindowOpacity(overlayWindow, 0.0f);
        }
        ImGui::SetWindowFontScale(1.0f);
    }
    ImGui::EndChild();

    ImGui::End();
}
