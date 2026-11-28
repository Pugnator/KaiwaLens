#include "tour/tour_chapters.hh"
#include "tour/tour_window.hh"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "kaiwa_app.hh"
#include "kaiwa/platform/locale.hh"
#include "kaiwa/platform/hotkeys.hh"
#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/process.hh"
#include "kaiwa_theme.hh"
#include "welcome_window.hh"
#include "kaiwalens.hh"
#include "kaiwa/platform/display.hh"
#include "settings/manager.hh"
#include "dicts/dict_mgmt.hh"
#include "nihongo/anki/ac_note_type.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"
#include "watch_hearing.hh"
#include "update/model_updater.hh"
#include "metrics/profiler.hh"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hh"
#endif
#include "window_show.hh"

namespace ui = KaiwaUI::Text;

// Settings, laid out by the UI oracle (docs/ui/oracle, 2026-10-02): one body
// size throughout, one heading painter, sections in the order a learner
// meets them, and what only an expert would touch under an "Advanced" fold
// inside its own section. A job's status sits with the job that has it, and
// a progress bar is drawn only while something is in progress.

namespace
{
/// The body size: the atlas is built at 2x, so 0.5 is normal text.
constexpr float kBody = 0.5f;

struct DictionaryDisplayEntry
{
    std::string name;
    bool enabled;
    time_t lastUpdate;
    std::optional<bool> installed;
};

/// A dictionary as the learner knows it: "Words (JMdict)", not JMDICT. The
/// registry's name when no phrase has been written for it yet.
std::string dictionaryLabel(const std::string &name)
{
    const std::string key = ui::keyFor("settings.dictionaries.name.", ui::slug(name));
    return ui::has(key) ? std::string(ui::tr(key)) : name;
}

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

/// A published corpus version as the date it is: 20261002 as 2026-10-02, and
/// since a second corpus could come the same day, 202610021730 as
/// 2026-10-02 17:30.
std::string versionDate(const std::string &version)
{
    const bool digits = std::ranges::all_of(version, [](char c) { return c >= '0' && c <= '9'; });
    if (digits && (version.size() == 8 || version.size() == 12))
    {
        std::string out = version.substr(0, 4) + "-" + version.substr(4, 2) + "-" + version.substr(6, 2);
        if (version.size() == 12)
        {
            out += " " + version.substr(8, 2) + ":" + version.substr(10, 2);
        }
        return out;
    }
    return version;
}

/// Saves the interface language the learner chose; "" means Windows'.
void saveLanguageChoice(const std::string &code)
{
    auto &settings = Settings::SettingsManager::get();
    settings.setString("ui.language", code);
    KaiwaUI::Tasks::saveSettings();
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
    ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x,
                                     widest + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetFrameHeight()));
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

/// A text setting, saved when its field loses focus rather than per
/// keystroke: a half-typed deck name or address is not a setting.
/// @p allowEmpty: empty is a value (it switches the translator off);
/// otherwise an emptied field keeps what was saved.
void drawTextSetting(const char *labelKey, const char *key, const char *fallback, bool allowEmpty,
                     bool inlineLabel = true)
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
    ImGui::SetNextItemWidth(std::min(220.0f, ImGui::GetContentRegionAvail().x));
    const std::string id = "###" + std::string(labelKey);
    ImGui::InputText(inlineLabel ? ui::label(labelKey) : id.c_str(), &it->second);
    if (ImGui::IsItemDeactivatedAfterEdit() && (allowEmpty || !it->second.empty()))
    {
        settings.setString(key, it->second);
        KaiwaUI::Tasks::saveSettings();
    }
}

/// A job's progress: the bar, and on the same row the one button that
/// stops it, or "Cancelling…" once that has been asked. @p fraction below
/// zero is a step with no total, drawn as motion rather than a bar stuck
/// at 0. True when the button was pressed.
bool drawProgressRow(float fraction, const char *buttonKey, bool cancelling, const char *id)
{
    const char *button = cancelling ? ui::label("setup.cancelling", id) : ui::label(buttonKey, id);
    const float buttonWidth = ImGui::CalcTextSize(button, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float barWidth = (std::max)(ImGui::GetFontSize() * 6.0f,
                                      ImGui::GetContentRegionAvail().x - buttonWidth - ImGui::GetStyle().ItemSpacing.x);
    if (fraction < 0.0f)
    {
        ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(barWidth, 0), "");
    }
    else
    {
        const std::string percent =
            ui::fill("common.percent", {{"value", ui::number(static_cast<int64_t>(fraction * 100.0f + 0.5f))}});
        ImGui::ProgressBar(fraction, ImVec2(barWidth, 0), percent.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(cancelling);
    const bool pressed = kaiwaSecondaryButton(button);
    ImGui::EndDisabled();
    return pressed && !cancelling;
}

/// A button that cannot run while another job does, and says why.
bool jobButton(const char *label, bool primary, bool otherJobRunning)
{
    ImGui::BeginDisabled(otherJobRunning);
    const bool pressed = primary ? kaiwaPrimaryButton(label) : kaiwaSecondaryButton(label);
    ImGui::EndDisabled();
    if (otherJobRunning)
    {
        ImGui::SetItemTooltip("%s", ui::tr("settings.another_job"));
    }
    return pressed && !otherJobRunning;
}

/// What went wrong, folded: a copyable text the learner can paste into a
/// report, out of the way of anyone who will just press Retry.
void drawDetails(const std::string &detail, const char *id)
{
    if (detail.empty())
    {
        return;
    }
    if (ImGui::TreeNodeEx(ui::label("settings.details", id)))
    {
        static std::unordered_map<std::string, std::string> shown;
        std::string &text = shown[id];
        text = detail;
        ImGui::InputTextMultiline("##detail", &text, ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 4.0f),
                                  ImGuiInputTextFlags_ReadOnly);
        ImGui::TreePop();
    }
}

/// The reading in latin or cyrillic letters under the card's kana: off,
/// Hepburn or Polivanov. Off until chosen; the system the interface's
/// language reads in is offered first (Polivanov for Russian).
float wordCardLabelWidth()
{
    RECORD_CALL();
    float width = 0;
    for (const char *key : {"settings.romanization", "settings.flashcards.deck", "settings.flashcards.note_type"})
    {
        width = std::max(width, ImGui::CalcTextSize(ui::tr(key)).x);
    }
    return width;
}

void drawRomanizationChoice()
{
    auto &sm = Settings::SettingsManager::get();
    const std::string current = Settings::getRomanizationMode();
    std::vector<std::string> modes = {"off", "hepburn", "polivanov"};
    if (ui::currentCode() == "ru")
    {
        modes = {"off", "polivanov", "hepburn"};
    }
    const auto labelOf = [](const std::string &mode)
    { return std::string(ui::tr(ui::keyFor("settings.romanization.", mode))); };
    const std::string shown = std::ranges::find(modes, current) != modes.end() ? current : "off";
    if (ImGui::BeginTable("TransliterationFields", 2, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, wordCardLabelWidth());
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(ui::tr("settings.romanization"));
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(std::min(ImGui::GetFontSize() * 14.0f, ImGui::GetContentRegionAvail().x));
        if (ImGui::BeginCombo("###settings.romanization", labelOf(shown).c_str()))
        {
            for (const auto &mode : modes)
            {
                if (ImGui::Selectable(labelOf(mode).c_str(), mode == shown))
                {
                    sm.setString("card.romanization", mode);
                    KaiwaUI::Tasks::saveSettings();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::EndTable();
    }
    kaiwaHint(ui::tr("settings.romanization.hint"));
}

void drawAppearance()
{
    kaiwaSectionHeader(ui::tr("settings.appearance"));
    // Applied on the spot rather than on restart: a theme you cannot see
    // until next launch is a theme nobody picks correctly first time.
    // applyKaiwaTheme only rewrites ImGuiStyle, which is safe between frames.
    int32_t current = (kaiwaThemeMode() == KaiwaThemeMode::Dark) ? 1 : 0;
    if (ImGui::BeginTable("AppearanceFields", 2, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(ui::tr("settings.theme"));
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(std::min(180.0f, ImGui::GetContentRegionAvail().x));
        const char *themes[] = {ui::tr("settings.theme.light"), ui::tr("settings.theme.dark")};
        if (ImGui::Combo("##kaiwa_theme", &current, themes, 2))
        {
            setKaiwaTheme(current == 1 ? KaiwaThemeMode::Dark : KaiwaThemeMode::Light);
        }

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(ui::tr("settings.language"));
        ImGui::TableSetColumnIndex(1);
        drawLanguageList();
        ImGui::EndTable();
    }
    if (ui::currentCode() != "en")
    {
        kaiwaHint(ui::tr("settings.language.content_note"));
    }
}

void drawWordCard()
{
    drawRomanizationChoice();
}

/// The reading strip's colours (spec 022, FR-004): after how many different
/// days a word counts as learning, and as known. Known always needs more
/// days than learning; each is saved on change, and Watch uses them from
/// the next line it builds.
void watchToggle(const char *key, const char *setting, bool fallback)
{
    auto &settings = Settings::SettingsManager::get();
    bool value = settings.getBool(setting, fallback);
    if (ImGui::Checkbox(ui::label(key), &value))
    {
        settings.setBool(setting, value);
        KaiwaUI::Tasks::saveSettings();
    }
}
void watchSlider(const char *key, const char *setting, float fallback, float low, float high, const char *format)
{
    auto &settings = Settings::SettingsManager::get();
    float value = settings.getFloat(setting, fallback);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::SliderFloat(ui::label(key), &value, low, high, format))
    {
        settings.setFloat(setting, value);
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        KaiwaUI::Tasks::saveSettings();
    }
}
void watchPosition(const char *key, const char *setting, const char *fallback)
{
    auto &settings = Settings::SettingsManager::get();
    const auto position = settings.getString(setting, fallback);
    constexpr const char *top = "above", *bottom = "below";
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::BeginCombo(ui::label(key),
                          ui::tr(position == bottom ? "settings.strip.layer.bottom" : "settings.strip.layer.top")))
    {
        if (ImGui::Selectable(ui::tr("settings.strip.layer.top"), position == top))
        {
            settings.setString(setting, top);
            KaiwaUI::Tasks::saveSettings();
        }
        if (ImGui::Selectable(ui::tr("settings.strip.layer.bottom"), position == bottom))
        {
            settings.setString(setting, bottom);
            KaiwaUI::Tasks::saveSettings();
        }
        ImGui::EndCombo();
    }
}
void watchMeaningColor()
{
    auto &settings = Settings::SettingsManager::get();
    const auto rgb = settings.getInt("strip.meaning_color", 0xffffff);
    float color[3] = {static_cast<float>((rgb >> 16) & 255) / 255.0f, static_cast<float>((rgb >> 8) & 255) / 255.0f,
                      static_cast<float>(rgb & 255) / 255.0f};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::ColorEdit3(ui::label("settings.strip.meaning.color"), color, ImGuiColorEditFlags_NoInputs))
    {
        settings.setInt("strip.meaning_color", (static_cast<int32_t>(color[0] * 255 + 0.5f) << 16) |
                                                   (static_cast<int32_t>(color[1] * 255 + 0.5f) << 8) |
                                                   static_cast<int32_t>(color[2] * 255 + 0.5f));
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        KaiwaUI::Tasks::saveSettings();
    }
}

void drawWatchVisuals()
{
    auto &settings = Settings::SettingsManager::get();
    // The switch the 0.40.32 notes sent learners here for (spec 023 FR-025,
    // #388). Watch re-reads it on its capture tick, so it takes effect
    // without leaving Watch.
    bool stripOn = settings.getBool("strip.enabled", true);
    if (ImGui::Checkbox(ui::label("settings.strip.enabled"), &stripOn))
    {
        settings.setBool("strip.enabled", stripOn);
        KaiwaUI::Tasks::saveSettings();
    }
    bool onSubtitles = settings.getBool("strip.on_subtitles", false);
    if (ImGui::Checkbox(ui::label("settings.strip.on_subtitles"), &onSubtitles))
    {
        settings.setBool("strip.on_subtitles", onSubtitles);
        if (onSubtitles)
        {
            settings.setBool("strip.enabled", true);
        }
        KaiwaUI::Tasks::saveSettings();
    }
    kaiwaHint(ui::tr("settings.strip.hint"));
    const std::array<const char *, 4> readingModes = {"off", "kana", "romaji", "kiriji"};
    const std::array<const char *, 4> readingLabels = {
        ui::key("settings.strip.reading.off"), ui::key("settings.strip.reading.kana"),
        ui::key("settings.strip.reading.romaji"), ui::key("settings.strip.reading.kiriji")};
    const std::string readingMode = settings.getString("strip.reading_mode", "kana");
    size_t selected = 1;
    for (size_t i = 0; i < readingModes.size(); ++i)
    {
        if (readingMode == readingModes[i])
        {
            selected = i;
        }
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::BeginCombo(ui::label("settings.strip.reading"), ui::tr(readingLabels[selected])))
    {
        for (size_t i = 0; i < readingModes.size(); ++i)
        {
            if (ImGui::Selectable(ui::tr(readingLabels[i]), i == selected))
            {
                settings.setString("strip.reading_mode", readingModes[i]);
                KaiwaUI::Tasks::saveSettings();
            }
        }
        ImGui::EndCombo();
    }
    kaiwaHint(ui::tr("settings.strip.reading.hint"));
    const std::array<const char *, 2> coverageModes = {"kanji", "all"};
    const std::array<const char *, 2> coverageLabels = {ui::key("settings.strip.reading.kanji_only"),
                                                        ui::key("settings.strip.reading.kanji_kana")};
    const auto coverage = settings.getString("strip.reading_coverage", "kanji");
    const size_t selectedCoverage = coverage == "all" ? 1 : 0;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::BeginCombo(ui::label("settings.strip.reading.coverage"), ui::tr(coverageLabels[selectedCoverage])))
    {
        for (size_t i = 0; i < coverageModes.size(); ++i)
        {
            if (ImGui::Selectable(ui::tr(coverageLabels[i]), i == selectedCoverage))
            {
                settings.setString("strip.reading_coverage", coverageModes[i]);
                KaiwaUI::Tasks::saveSettings();
            }
        }
        ImGui::EndCombo();
    }
    const int32_t rgb = settings.getInt("strip.reading_color", 0xffffff);
    float color[3] = {static_cast<float>((rgb >> 16) & 255) / 255.0f, static_cast<float>((rgb >> 8) & 255) / 255.0f,
                      static_cast<float>(rgb & 255) / 255.0f};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::ColorEdit3(ui::label("settings.strip.reading.color"), color, ImGuiColorEditFlags_NoInputs))
    {
        const int32_t packed = (static_cast<int32_t>(color[0] * 255.0f + 0.5f) << 16) |
                               (static_cast<int32_t>(color[1] * 255.0f + 0.5f) << 8) |
                               static_cast<int32_t>(color[2] * 255.0f + 0.5f);
        settings.setInt("strip.reading_color", packed);
        KaiwaUI::Tasks::saveSettings();
    }
    bool contrast = settings.getBool("strip.reading_auto_contrast", true);
    if (ImGui::Checkbox(ui::label("settings.strip.reading.contrast"), &contrast))
    {
        settings.setBool("strip.reading_auto_contrast", contrast);
        KaiwaUI::Tasks::saveSettings();
    }
    float readingSize = settings.getFloat("strip.reading_size_percent", 50.0f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::SliderFloat(ui::label("settings.strip.reading.size"), &readingSize, 25.0f, 150.0f, "%.0f%%"))
    {
        settings.setFloat("strip.reading_size_percent", readingSize);
        KaiwaUI::Tasks::saveSettings();
    }
    kaiwaHint(ui::tr("settings.strip.reading.appearance_hint"));
    watchPosition(ui::key("settings.strip.reading.position"), "strip.reading_position", "above");
    watchSlider(ui::key("settings.strip.reading.offset_x"), "strip.reading_offset_x", 0, -100, 100,
                ui::tr("settings.strip.format.pixels"));
    watchSlider(ui::key("settings.strip.reading.offset_y"), "strip.reading_offset_y", 0, -100, 100,
                ui::tr("settings.strip.format.pixels"));
    ImGui::Separator();
    watchToggle(ui::key("settings.strip.meaning.enabled"), "strip.meanings", false);
    watchMeaningColor();
    watchSlider(ui::key("settings.strip.meaning.size"), "strip.meaning_size_percent", 35, 25, 150, "%.0f%%");
    watchPosition(ui::key("settings.strip.meaning.position"), "strip.meaning_position", "below");
    watchSlider(ui::key("settings.strip.meaning.offset_x"), "strip.meaning_offset_x", 0, -100, 100,
                ui::tr("settings.strip.format.pixels"));
    watchSlider(ui::key("settings.strip.meaning.offset_y"), "strip.meaning_offset_y", 0, -100, 100,
                ui::tr("settings.strip.format.pixels"));
    kaiwaHint(ui::tr("settings.strip.meaning.hint"));
    ImGui::Separator();
    watchToggle(ui::key("settings.strip.recording.enabled"), "strip.record_helpers", false);
    kaiwaHint(ui::tr("settings.strip.recording.hint"));
    watchToggle(ui::key("settings.strip.hover.enabled"), "strip.hover_info", true);
    watchSlider(ui::key("settings.strip.hover.delay"), "strip.hover_delay_ms", 350, 0, 1000,
                ui::tr("settings.strip.format.ms"));
    ImGui::Separator();
    watchToggle(ui::key("settings.strip.stability.text"), "strip.stabilize_text", true);
    watchSlider(ui::key("settings.strip.stability.hold"), "strip.text_hold_ms", 300, 0, 1200,
                ui::tr("settings.strip.format.ms"));
    watchSlider(ui::key("settings.strip.stability.blank"), "strip.blank_hold_ms", 600, 0, 1500,
                ui::tr("settings.strip.format.ms"));
    watchSlider(ui::key("settings.strip.stability.stale"), "strip.stale_ms", 2000, 500, 5000,
                ui::tr("settings.strip.format.ms"));
    watchSlider(ui::key("settings.strip.stability.position"), "strip.position_smoothing", 75, 0, 95, "%.0f%%");
    kaiwaHint(ui::tr("settings.strip.stability.hint"));
}

void drawReadingStrip()
{
    auto &settings = Settings::SettingsManager::get();
    int32_t learningDays = settings.getInt("strip.familiarity.learning_days", 2);
    int32_t knownDays = settings.getInt("strip.familiarity.known_days", 5);
    drawWatchVisuals();
    ImGui::SetNextItemWidth(160.0f);
    if (ImGui::InputInt(ui::label("settings.strip.learning_days"), &learningDays))
    {
        learningDays = std::clamp(learningDays, 1, 364);
        settings.setInt("strip.familiarity.learning_days", learningDays);
        if (knownDays <= learningDays)
        {
            settings.setInt("strip.familiarity.known_days", learningDays + 1);
        }
        KaiwaUI::Tasks::saveSettings();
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
        KaiwaUI::Tasks::saveSettings();
    }
    // An external translator, off unless an address is set: with none, no
    // line is sent anywhere (FR-009). Folded: most learners never set one.
    if (ImGui::TreeNodeEx(ui::label("settings.strip.translator", "strip_translator")))
    {
        kaiwaHint(ui::tr("settings.strip.translator.hint"));
        drawTextSetting(ui::key("settings.strip.translator_endpoint"), "strip.translator.endpoint", "", true);
        drawTextSetting(ui::key("settings.strip.translator_name"), "strip.translator.name", "", true);
        ImGui::TreePop();
    }
}

/// Where the card's Save puts a word (spec 022, US3): an Anki deck, made if
/// missing, and a note type that must exist.
void drawAnki()
{
    kaiwaSectionHeader(ui::tr("settings.flashcards"));
    kaiwaHint(ui::tr("settings.flashcards.hint"));
    if (ImGui::BeginTable("AnkiFields", 2, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, wordCardLabelWidth());
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(ui::tr("settings.flashcards.deck"));
        ImGui::TableSetColumnIndex(1);
        drawTextSetting(ui::key("settings.flashcards.deck"), "anki.save.deck", "KaiwaLens", false, false);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(ui::tr("settings.flashcards.note_type"));
        ImGui::TableSetColumnIndex(1);
        drawTextSetting(ui::key("settings.flashcards.note_type"), "anki.save.model", Anki::kNoteTypeName, false, false);
        ImGui::EndTable();
    }
}

#ifdef KAIWA_HAS_PADDLEOCR
/// The model set's version as last read; nullopt while it is being read.
/// UI thread only.
std::optional<std::string> g_modelVersion;
/// The generation g_modelVersion was asked for, and the frame the section
/// was last drawn on (a gap means it was folded and opened again).
uint32_t g_modelVersionFor = 0;
int32_t g_modelSetDrawnFrame = -2;
/// Raised by a model update that installed a new set: read it again.
std::atomic<uint32_t> g_modelSetGeneration{1};

/// The model set's version, read on the Local lane (2026-10-06): the
/// section is drawn every frame it is open, and the version file - two,
/// when there is no download - was read on every one of them. Read again
/// each time the section opens and after an update installs a set.
const std::optional<std::string> &modelSetVersion()
{
    const int32_t frame = ImGui::GetFrameCount();
    const bool reopened = frame > g_modelSetDrawnFrame + 1;
    g_modelSetDrawnFrame = frame;
    const uint32_t generation = g_modelSetGeneration.load(std::memory_order_acquire);
    if (reopened || g_modelVersionFor != generation)
    {
        g_modelVersionFor = generation;
        g_modelVersion.reset();
        KaiwaUI::Tasks::run(
            [generation]
            {
                std::string version = Update::installedModelVersion(Settings::getModelsDir() + "/ppocr");
                if (version.empty())
                {
                    // Nothing downloaded: the bundle the program shipped
                    // with, which an installed copy keeps apart from its
                    // downloads.
                    version = Update::installedModelVersion(Settings::getResourcesDir() + "/models/ppocr");
                }
                KaiwaUI::Tasks::post(
                    [generation, version]
                    {
                        if (g_modelVersionFor == generation)
                        {
                            g_modelVersion = version;
                        }
                    });
            });
    }
    return g_modelVersion;
}

/// The model set in use, and a check for a newer one where a manifest is
/// published (#281). Under Advanced: the set changes with the program.
void drawModelSet(Settings::SettingsManager &sm)
{
    const std::optional<std::string> &installedVersion = modelSetVersion();
    if (!installedVersion.has_value())
    {
        ImGui::TextDisabled("%s", ui::tr("setup.checking"));
    }
    else
    {
        ImGui::TextUnformatted(
            ui::fill("settings.recognition.bundle",
                     {{"version", installedVersion->empty() ? std::string(ui::tr("settings.recognition.unversioned"))
                                                            : *installedVersion}})
                .c_str());
    }

    static std::atomic<bool> modelUpdateRunning{false};
    static std::mutex modelUpdateMutex;
    static std::string modelUpdateStatus;

    // Models are welded to the build (#281). Offering a remote check when no
    // manifest is published would invite the user to wait on a request that
    // cannot succeed, so the button appears only if a URL is set.
    const std::string manifestUrl = sm.getString("ocr.models.manifest_url", "");
    if (manifestUrl.empty())
    {
        return;
    }
    if (modelUpdateRunning.load(std::memory_order_acquire))
    {
        ImGui::TextUnformatted(ui::tr("settings.recognition.checking_models"));
    }
    else if (kaiwaSecondaryButton(ui::label("settings.recognition.check_models")))
    {
        modelUpdateRunning.store(true, std::memory_order_release);
        std::thread(
            [manifestUrl]()
            {
                std::string message;
                auto status = Update::ModelUpdateStatus::DownloadFailed;
                try
                {
                    status = Update::updateModels(manifestUrl, Settings::getModelsDir() + "/ppocr", message);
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
                // Whatever it did, the version shown is read again.
                g_modelSetGeneration.fetch_add(1, std::memory_order_acq_rel);
                modelUpdateRunning.store(false, std::memory_order_release);
            })
            .detach();
    }
    std::lock_guard<std::mutex> lock(modelUpdateMutex);
    if (!modelUpdateStatus.empty())
    {
        ImGui::TextWrapped("%s", modelUpdateStatus.c_str());
    }
}
#endif

/// Hear (specs 065, 066): its speech model, and where it stands. Switching it
/// on is its hotkey, which asks for the model on first use; its text size and
/// detector are in its own settings window.
void drawHearing()
{
    kaiwaSectionHeader(ui::tr("settings.hearing"));
    kaiwaHint(ui::tr("settings.hearing.hint"));
    // Offered where the runtime has DirectML. The device picks the model's
    // form, so the model line below follows the choice.
    if (KaiwaUI::WatchHearing::runtimeHasDirectML())
    {
        auto &settings = Settings::SettingsManager::get();
        const std::array<std::string, 3> providers = {"auto", "cpu", "directml"};
        const std::array<const char *, 3> providerLabels = {ui::key("settings.recognition.provider.auto"),
                                                            ui::key("settings.recognition.provider.cpu"),
                                                            ui::key("settings.recognition.provider.gpu")};
        const std::string provider = settings.getString("asr.execution_provider", "auto");
        const size_t selected = provider == "cpu" ? 1 : (provider == "directml" ? 2 : 0);
        if (ImGui::BeginCombo(ui::label("settings.recognition.provider", "hear_provider"),
                              ui::tr(providerLabels[selected])))
        {
            for (size_t i = 0; i < providers.size(); ++i)
            {
                if (ImGui::Selectable(ui::tr(providerLabels[i]), i == selected) && i != selected)
                {
                    settings.setString("asr.execution_provider", providers[i]);
                    KaiwaUI::Tasks::saveSettings();
                    if (kaiwaHearSession.load(std::memory_order_relaxed))
                    {
                        KaiwaUI::WatchHearing::restart(); // a Hear that is on loads the model on the new device
                    }
                }
            }
            ImGui::EndCombo();
        }
        kaiwaHint(ui::tr("settings.hearing.provider.hint"));
    }
    if (KaiwaUI::WatchHearing::modelReady())
    {
        ImGui::TextUnformatted(
            ui::fill("settings.hearing.model_ready", {{"model", KaiwaUI::WatchHearing::modelName()}}).c_str());
    }
    else
    {
        kaiwaStatusText(KaiwaStatus::Warning, ui::tr("settings.hearing.model_missing"));
        if (kaiwaSecondaryButton(ui::label("settings.hearing.download")))
        {
            showSpeechModelPrompt();
        }
    }
    // Where hearing is: what it is listening to while it works, and why not
    // when it does not.
    const KaiwaUI::WatchHearing::Status status = KaiwaUI::WatchHearing::status();
    if (status.active || status.key == ui::key("watch.hearing.starting"))
    {
        kaiwaHint(ui::fill(status.key, {{"detail", status.detail}}).c_str());
    }
    else if (!status.key.empty())
    {
        kaiwaStatusText(KaiwaStatus::Warning, ui::fill(status.key, {{"detail", status.detail}}).c_str());
    }
}

void drawTextRecognition()
{
#ifdef KAIWA_HAS_PADDLEOCR
    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
    auto &sm = Settings::SettingsManager::get();
    // Said only when it is a problem; "Ready" told nobody anything.
    if (!ocrMgr.isReady())
    {
        kaiwaStatusText(KaiwaStatus::Warning, ui::tr(ocrMgr.modelsMissing() ? "settings.recognition.models_missing"
                                                                            : "settings.recognition.unavailable"));
    }

    // The page's own furigana, read as lines of their own. Hidden by
    // default; the owner asked for it to stay switchable for now.
    bool hideFurigana = sm.getBool("ocr.hide_printed_furigana", true);
    if (ImGui::Checkbox(ui::label("settings.recognition.hide_furigana"), &hideFurigana))
    {
        sm.setBool("ocr.hide_printed_furigana", hideFurigana);
        KaiwaUI::Tasks::saveSettings();
    }
    kaiwaHint(ui::tr("settings.recognition.hide_furigana.hint"));

    // ── Speed and accuracy ──────────────────────────────────────────────
    // Capture size: larger finds small text and takes longer. Watch has
    // its own limit below, for repeated reads. The numbers are under
    // Advanced, for someone who knows what they do.
    static constexpr std::array<int32_t, 4> kSides = {640, 960, 1280, 1600}; // [H] 960 is the default
    static const std::array<const char *, 4> kSteps = {
        ui::key("settings.recognition.speed.fastest"), ui::key("settings.recognition.speed.balanced"),
        ui::key("settings.recognition.speed.accurate"), ui::key("settings.recognition.speed.most_accurate")};
    const int32_t side = ocrMgr.maxSide();
    std::size_t nearest = 0;
    for (std::size_t i = 1; i < kSides.size(); ++i)
    {
        if (std::abs(kSides[i] - side) < std::abs(kSides[nearest] - side))
        {
            nearest = i;
        }
    }
    ImGui::Spacing();
    ImGui::TextUnformatted(ui::tr("settings.recognition.speed"));
    for (std::size_t i = 0; i < kSides.size(); ++i)
    {
        if (i > 0)
        {
            ImGui::SameLine();
        }
        if (ImGui::RadioButton(ui::label(kSteps[i]), nearest == i && kSides[i] == side) && kSides[i] != side)
        {
            ocrMgr.setMaxSide(kSides[i]);
            sm.setInt("ocr.paddleocr.max_side", kSides[i]);
            KaiwaUI::Tasks::saveSettings();
        }
    }
    kaiwaHint(ui::tr("settings.recognition.speed.tip"));

    // Keep the choice visible even on a CPU-only runtime. This lets a user see
    // the default and select GPU ahead of a provider becoming available; the
    // engine safely falls back to CPU until its provider is present.
    const std::string gpuProvider = ocrMgr.gpuProvider();
    {
        const std::string gpuSetting = gpuProvider.empty() ? "gpu" : gpuProvider;
        const std::array<std::string, 3> providers = {"auto", "cpu", gpuSetting};
        const std::array<const char *, 3> providerLabels = {ui::key("settings.recognition.provider.auto"),
                                                            ui::key("settings.recognition.provider.cpu"),
                                                            ui::key("settings.recognition.provider.gpu")};
        const std::string provider = sm.getString("ocr.paddleocr.execution_provider", "auto");
        const size_t selectedProvider = provider == "cpu" ? 1 : (provider == gpuSetting ? 2 : 0);
        if (ImGui::BeginCombo(ui::label("settings.recognition.provider"), ui::tr(providerLabels[selectedProvider])))
        {
            for (size_t i = 0; i < providers.size(); ++i)
            {
                if (ImGui::Selectable(ui::tr(providerLabels[i]), i == selectedProvider))
                {
                    sm.setString("ocr.paddleocr.execution_provider", providers[i]);
                    ocrMgr.requestEngineReload();
                    KaiwaUI::Tasks::saveSettings();
                }
            }
            ImGui::EndCombo();
        }
        kaiwaHint(ui::tr("settings.recognition.provider.hint"));
    }

    if (ImGui::TreeNodeEx(ui::label("settings.advanced", "ocr_advanced")))
    {
        kaiwaHint(ui::tr("settings.recognition.advanced.hint"));
        if (ImGui::BeginTable("##recognition", 2, ImGuiTableFlags_SizingFixedFit))
        {
            kaiwaLabelValue(ui::tr("settings.recognition.engine"), ocrMgr.engineName());
            kaiwaLabelValue(ui::tr("settings.recognition.provider.active"), ocrMgr.executionProvider());
            ImGui::EndTable();
        }

        // Read live each frame: the speed choice above and Restore defaults
        // change the same numbers. Saved when a slider is let go.
        float detThresh = ocrMgr.detThreshold();
        if (ImGui::SliderFloat(ui::label("settings.recognition.det_threshold"), &detThresh, 0.05f, 0.95f, "%.2f"))
        {
            ocrMgr.setDetThreshold(detThresh);
            sm.setFloat("ocr.det_threshold", detThresh);
        }
        const bool detLetGo = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("%s", ui::tr("settings.recognition.det_threshold.tip"));

        float recThresh = ocrMgr.recThreshold();
        if (ImGui::SliderFloat(ui::label("settings.recognition.rec_threshold"), &recThresh, 0.05f, 0.95f, "%.2f"))
        {
            ocrMgr.setRecThreshold(recThresh);
            sm.setFloat("ocr.rec_threshold", recThresh);
        }
        const bool recLetGo = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("%s", ui::tr("settings.recognition.rec_threshold.tip"));

        int32_t maxSide = ocrMgr.maxSide();
        if (ImGui::SliderInt(ui::label("settings.recognition.max_side"), &maxSide, 480, 1920))
        {
            ocrMgr.setMaxSide(maxSide);
            sm.setInt("ocr.paddleocr.max_side", maxSide);
        }
        const bool sideLetGo = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("%s", ui::tr("settings.recognition.max_side.tip"));

        int32_t watchSide = sm.getInt("ocr.watch.max_side", 480);
        if (ImGui::SliderInt(ui::label("settings.recognition.watch_max_side"), &watchSide, 480, 1920))
        {
            sm.setInt("ocr.watch.max_side", watchSide);
        }
        const bool watchSideLetGo = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("%s", ui::tr("settings.recognition.watch_max_side.tip"));

        int32_t timeoutMs = ocrMgr.timeoutMs();
        if (ImGui::SliderInt(ui::label("settings.recognition.timeout"), &timeoutMs, 1000, 15000))
        {
            ocrMgr.setTimeoutMs(timeoutMs);
            sm.setInt("ocr.timeout_ms", timeoutMs); // persist like the neighbours (#284)
        }
        const bool timeoutLetGo = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("%s", ui::tr("settings.recognition.timeout.tip"));
        if (detLetGo || recLetGo || sideLetGo || watchSideLetGo || timeoutLetGo)
        {
            KaiwaUI::Tasks::saveSettings();
        }

        // The defaults the engine is built with (ocr_engine_factory.cc,
        // ocr_manager.cc).
        if (kaiwaSecondaryButton(ui::label("settings.recognition.restore_defaults")))
        {
            ocrMgr.setDetThreshold(0.3f);
            ocrMgr.setRecThreshold(0.3f);
            ocrMgr.setMaxSide(960);
            ocrMgr.setTimeoutMs(5000);
            sm.setFloat("ocr.det_threshold", 0.3f);
            sm.setFloat("ocr.rec_threshold", 0.3f);
            sm.setInt("ocr.paddleocr.max_side", 960);
            sm.setInt("ocr.watch.max_side", 480);
            sm.setInt("ocr.timeout_ms", 5000);
            KaiwaUI::Tasks::saveSettings();
        }

        ImGui::Spacing();
        drawModelSet(sm);
        ImGui::TreePop();
    }
#else
    ImGui::TextUnformatted(ui::tr("settings.recognition.not_built"));
#endif
}

/// The published dictionaries: what is installed, whether a newer set is
/// out, and the one action that follows from that. While the download
/// runs, its step and progress; after, what happened and what to do next.
void drawCorpusBlock(const PublishedCorpusView &corpus, bool buildRunning)
{
    if (corpus.running)
    {
        // The stage is a token the download reports; its sentence is the
        // one the setup screen shows (research R17 F11).
        const std::string stageKey = ui::keyFor("update.corpus.", corpus.stage);
        ImGui::TextWrapped("%s", !corpus.stage.empty() && ui::has(stageKey) ? ui::tr(stageKey)
                                                                            : ui::tr("setup.stage.default"));
        const float fraction = corpus.percent >= 0 ? static_cast<float>(corpus.percent) / 100.0f : -1.0f;
        if (drawProgressRow(fraction, ui::key("setup.cancel"), corpus.cancelRequested, "corpus_cancel"))
        {
            requestPublishedCorpusCancel();
        }
        return;
    }
    if (corpus.hasResult && corpus.success && corpus.restartNeeded)
    {
        // Installed at once: KaiwaLens restarts to put it in, the one moment
        // nothing has the corpus open (installDownloadedDictionaries).
        if (corpus.restartFailed)
        {
            kaiwaStatusText(KaiwaStatus::Danger, ui::tr("setup.status.restart_failed"));
        }
        else
        {
            ImGui::TextUnformatted(ui::tr("update.corpus.installing"));
        }
        return;
    }
    if (corpus.hasResult && !corpus.success && !corpus.error.empty())
    {
        kaiwaStatusText(KaiwaStatus::Danger, ui::tr("settings.dictionaries.failed"));
        if (jobButton(ui::label("setup.retry", "corpus_retry"), true, buildRunning))
        {
            startPublishedCorpusFetch();
        }
        drawDetails(corpus.error, "corpus_details");
        return;
    }

    // At rest: what is here, and whether there is anything newer.
    const CorpusOfferView offer = getCorpusOfferView();
    const auto downloadRow = [&](bool primary, const std::string &size)
    {
        if (jobButton(ui::label("settings.download_dictionaries"), primary, buildRunning))
        {
            startPublishedCorpusFetch();
        }
        if (!size.empty())
        {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", size.c_str());
        }
    };
    const std::string offerSize =
        offer.downloadBytes > 0
            ? ui::fill("settings.dictionaries.download_size",
                       {{"size", ui::number(static_cast<int64_t>((offer.downloadBytes + 500000) / 1000000))}})
            : std::string();
    const std::string installed = versionDate(offer.installed);
    if (firstRunSetupNeeded())
    {
        kaiwaStatusText(KaiwaStatus::Warning, ui::tr("settings.dictionaries.not_installed"));
        downloadRow(true, ui::tr("setup.size"));
    }
    else if (!offer.required.empty())
    {
        // This version cannot use them (spec 038); the reason under Details.
        kaiwaStatusText(KaiwaStatus::Danger, ui::tr("settings.dictionaries.required"));
        downloadRow(true, offerSize);
        drawDetails(offer.required, "corpus_required");
    }
    else if (offer.checked && offer.newer)
    {
        ImGui::TextWrapped(
            "%s", installed.empty()
                      ? ui::fill("settings.dictionaries.newer_only", {{"latest", versionDate(offer.published)}}).c_str()
                      : ui::fill("settings.dictionaries.newer",
                                 {{"installed", installed}, {"latest", versionDate(offer.published)}})
                            .c_str());
        downloadRow(true, offerSize);
    }
    else if (offer.checked)
    {
        kaiwaStatusText(KaiwaStatus::Success, ui::fill("settings.dictionaries.up_to_date", {{"installed", installed}}));
    }
    else
    {
        // Not asked yet, or kaiwalens.org did not answer: what is known,
        // and the download for whoever wants it anyway.
        ImGui::TextUnformatted(installed.empty()
                                   ? ui::tr("settings.dictionaries.installed_unknown")
                                   : ui::fill("settings.dictionaries.installed", {{"installed", installed}}).c_str());
        downloadRow(false, offerSize);
    }
}

/// The large optional download (#342): pitch accent marks, shown only while
/// they are missing.
void drawOptionalDownloads(bool otherJobRunning)
{
    const auto accentView = getAccentDataView();
    if (accentView.fetching)
    {
        ImGui::TextDisabled("%s", ui::tr("settings.accent.adding"));
    }
    else if (accentView.refetchable)
    {
        ImGui::Spacing();
        kaiwaHint(ui::tr("settings.accent.missing"));
        if (jobButton(ui::label("settings.accent.add"), false, otherJobRunning))
        {
            startAccentDataRefetch();
        }
    }
    if (!accentView.messageKey.empty())
    {
        ImGui::TextWrapped("%s", ui::tr(accentView.messageKey));
    }
}

/// Building the dictionaries here from their original sources: its own
/// button and status, and which dictionaries go in.
void drawSourceBuild(const DictionaryUpdateView &build, bool corpusRunning,
                     std::vector<DictionaryDisplayEntry> &dictionaries)
{
    if (build.running)
    {
        if (!build.messageKey.empty())
        {
            ImGui::TextWrapped("%s", ui::tr(build.messageKey));
        }
        const float fraction = static_cast<float>((std::max)(0, (std::min)(build.progress, 100))) / 100.0f;
        if (drawProgressRow(fraction, ui::key("settings.stop"), build.cancelRequested, "build_stop"))
        {
            requestDictionaryUpdateCancel();
        }
    }
    else
    {
        if (jobButton(ui::label("settings.build_dictionaries"), false, corpusRunning))
        {
            startDictionaryUpdate();
        }
        if (build.hasResult)
        {
            // Three outcomes, not two (#318): a run that skipped
            // dictionaries did not fail, and is not complete either.
            if (!build.success)
            {
                kaiwaStatusText(KaiwaStatus::Danger, ui::tr("update.dict.result_failed"));
                if (!build.failed.empty())
                {
                    kaiwaHint(ui::fill("update.dict.failed_list", {{"names", ui::list(build.failed)}}));
                }
            }
            else if (build.complete)
            {
                kaiwaStatusText(KaiwaStatus::Success, ui::tr("update.dict.result_complete"));
            }
            else
            {
                kaiwaStatusText(KaiwaStatus::Warning, ui::tr("update.dict.result_skipped"));
                if (!build.disabled.empty())
                {
                    kaiwaHint(ui::fill("update.dict.skipped_list", {{"names", ui::list(build.disabled)}}));
                }
            }
        }
    }

    if (ImGui::BeginTable("DictionariesTable", 3,
                          ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
    {
        // No fixed widths: the headers size the columns, in whatever
        // language they are in (spec 024, FR-009).
        ImGui::TableSetupColumn(ui::tr("settings.dictionaries.name"));
        ImGui::TableSetupColumn(ui::tr("settings.dictionaries.include"));
        ImGui::TableSetupColumn(ui::tr("settings.dictionaries.last_built"));
        ImGui::TableHeadersRow();
        for (auto &entry : dictionaries)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(dictionaryLabel(entry.name).c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::PushID(entry.name.c_str());
            ImGui::BeginDisabled(build.running);
            if (ImGui::Checkbox("##include", &entry.enabled))
            {
                // It writes the settings file itself: on the Local lane. A
                // dictionary turned off is one setup no longer waits for,
                // so the corpus is judged again after it.
                KaiwaUI::Tasks::run(
                    [name = entry.name, enabled = entry.enabled]
                    {
                        Settings::setDictionaryEnabled(name, enabled);
                        invalidateCorpusStateCache();
                    });
            }
            ImGui::EndDisabled();
            ImGui::PopID();
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(formatTimestamp(entry.lastUpdate).c_str());
        }
        ImGui::EndTable();
    }
    if (dictionaries.empty())
    {
        ImGui::TextUnformatted(ui::tr("settings.dictionaries.none"));
    }
}

void drawDictionaryInventory(const std::vector<DictionaryDisplayEntry> &dictionaries)
{
    RECORD_CALL();
    kaiwaSectionHeader(ui::tr("settings.dictionaries.inventory"));
    const auto offer = getCorpusOfferView();
    if (ImGui::BeginTable("InstalledDictionaries", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn(ui::tr("settings.dictionaries.name"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn(ui::tr("settings.dictionaries.status"), ImGuiTableColumnFlags_WidthFixed,
                                ImGui::CalcTextSize(ui::tr("settings.dictionaries.missing")).x +
                                    ImGui::GetStyle().CellPadding.x * 2.0f);
        ImGui::TableSetupColumn(ui::tr("settings.dictionaries.date"), ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableHeadersRow();
        for (const auto &entry : dictionaries)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextWrapped("%s", dictionaryLabel(entry.name).c_str());
            ImGui::TableSetColumnIndex(1);
            const char *status = !entry.installed   ? "setup.checking"
                                 : *entry.installed ? "settings.dictionaries.present"
                                                    : "settings.dictionaries.missing";
            ImGui::TextWrapped("%s", ui::tr(status));
            ImGui::TableSetColumnIndex(2);
            const bool present = entry.installed.value_or(false);
            const std::string date = !present                   ? ui::tr("settings.dictionaries.unknown")
                                     : entry.lastUpdate         ? formatTimestamp(entry.lastUpdate)
                                     : !offer.installed.empty() ? ui::fill("settings.dictionaries.bundle_date",
                                                                           {{"date", versionDate(offer.installed)}})
                                                                : ui::tr("settings.dictionaries.unknown");
            ImGui::TextWrapped("%s", date.c_str());
        }
        ImGui::EndTable();
    }
}

void drawDictionaries(std::vector<DictionaryDisplayEntry> &dictionaries)
{
    const PublishedCorpusView corpus = getPublishedCorpusView();
    const DictionaryUpdateView build = getDictionaryUpdateView();
    drawCorpusBlock(corpus, build.running);
    drawOptionalDownloads(corpus.running || build.running);
    drawDictionaryInventory(dictionaries);

    if (ImGui::TreeNodeEx(ui::label("settings.advanced", "dict_advanced")))
    {
        // Where the dictionaries come from. A checkbox rather than a YAML
        // edit: the case for the source build is one a learner discovers at
        // a bad moment - the published set is behind the entry they are
        // looking at, or the host is down.
        auto &settings = Settings::SettingsManager::get();
        bool fromSource = corpusBuildFromSourceEnabled();
        if (ImGui::Checkbox(ui::label("settings.build_from_source"), &fromSource))
        {
            settings.setBool("corpus.build_from_source", fromSource);
            KaiwaUI::Tasks::saveSettings();
        }
        kaiwaHint(ui::tr("settings.build_from_source.hint"));
        if (fromSource || build.running || build.hasResult)
        {
            drawSourceBuild(build, corpus.running, dictionaries);
        }
        ImGui::TreePop();
    }
}

/// The folders the Help tab names. Found once, on the Local lane: finding
/// one makes it when it is missing (Locations::get), and the tab is drawn
/// every frame it is open - five folders made, or looked for, per frame.
struct FolderPaths
{
    std::string settings;
    std::string data;
    std::string dictionaryFile;
    std::string logs;
    std::string crashDumps;
};
std::optional<FolderPaths> g_folders; ///< UI thread only
bool g_foldersAsked = false;

/// Where your files are (spec 027 FR-014, T017). Nothing the program writes
/// is beside it any more, so the learner is told where it went: to back it
/// up, to attach a log to a report, or to find a crash dump.
void drawFolders()
{
    if (!ImGui::CollapsingHeader(ui::label("settings.folders"), ImGuiTreeNodeFlags_DefaultOpen))
    {
        return;
    }
    if (!g_foldersAsked)
    {
        g_foldersAsked = true;
        KaiwaUI::Tasks::run(
            []
            {
                using Kaiwa::Platform::LocationRole;
                namespace Locations = Kaiwa::Platform::Locations;
                FolderPaths found;
                found.settings = Locations::get(LocationRole::Config).string();
                found.data = Locations::get(LocationRole::Data).string();
                // Shown as a path reads, not as the system joined it:
                // "C:\...\KaiwaLens\./db/corpus.db3" looked like a mistake.
                found.dictionaryFile =
                    std::filesystem::path(Settings::getMainDatabasePath()).lexically_normal().make_preferred().string();
                found.logs = Locations::get(LocationRole::State).string();
                found.crashDumps = Locations::get(LocationRole::CrashDumps).string();
                KaiwaUI::Tasks::post([found] { g_folders = found; });
            });
    }
    if (!g_folders.has_value())
    {
        ImGui::TextDisabled("%s", ui::tr("setup.checking"));
    }
    else if (ImGui::BeginTable("##folders", 2, ImGuiTableFlags_SizingFixedFit))
    {
        kaiwaLabelValue(ui::tr("settings.folders.settings"), g_folders->settings);
        kaiwaLabelValue(ui::tr("settings.folders.data"), g_folders->data);
        kaiwaLabelValue(ui::tr("settings.folders.dictionary_file"), g_folders->dictionaryFile);
        kaiwaLabelValue(ui::tr("settings.folders.logs"), g_folders->logs);
        kaiwaLabelValue(ui::tr("settings.folders.crash_dumps"), g_folders->crashDumps);
        // On the Mac that folder is the system's (spec 028 T037): macOS
        // writes crash reports, KaiwaLens writes none.
        if (Kaiwa::Platform::session().system == Kaiwa::Platform::System::MacOS)
        {
            ImGui::SetItemTooltip("%s", ui::tr("settings.folders.crash_dumps_macos_tip"));
        }
        ImGui::EndTable();
    }
    ImGui::BeginDisabled(!g_folders.has_value());
    if (kaiwaSecondaryButton(ui::label("settings.folders.open_logs")) && g_folders.has_value())
    {
        // Another program is started: not on this thread, which only draws.
        KaiwaUI::Tasks::run([logs = g_folders->logs] { (void)Kaiwa::Platform::Process::openFolder(logs); },
                            KaiwaUI::Tasks::Lane::Network); // a failure is logged
    }
    ImGui::EndDisabled();
}

/// A shortcut as the tab edits it: the modifiers and one key, put together as
/// the settings write it ("Ctrl+Alt+X").
struct HotkeyEdit
{
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
    bool win = false;
    std::string key; ///< "A", "7", "F5"
};

HotkeyEdit hotkeyEditOf(const std::string &text)
{
    HotkeyEdit edit;
    if (const auto combo = Kaiwa::Platform::parseCombo(text))
    {
        edit.ctrl = (combo->modifiers & Kaiwa::Platform::ModCtrl) != 0;
        edit.alt = (combo->modifiers & Kaiwa::Platform::ModAlt) != 0;
        edit.shift = (combo->modifiers & Kaiwa::Platform::ModShift) != 0;
        edit.win = (combo->modifiers & Kaiwa::Platform::ModSuper) != 0;
        const auto code = static_cast<uint16_t>(combo->key);
        const auto first = static_cast<uint16_t>(Kaiwa::Platform::Key::F1);
        if (code >= first && code <= first + 23)
        {
            edit.key = "F" + std::to_string(code - first + 1);
        }
        else if (code < 128)
        {
            edit.key = std::string(1, static_cast<char>(code));
        }
    }
    return edit;
}

std::string hotkeyTextOf(const HotkeyEdit &edit)
{
    std::string text;
    if (edit.ctrl)
    {
        text += "Ctrl+";
    }
    if (edit.alt)
    {
        text += "Alt+";
    }
    if (edit.shift)
    {
        text += "Shift+";
    }
    if (edit.win)
    {
        text += "Win+";
    }
    return text + edit.key;
}

/// Whether the shortcut may be taken: a letter or digit alone would be
/// stolen from every program, so those need a modifier; F keys may stand alone.
bool hotkeyAllowed(const HotkeyEdit &edit)
{
    return !edit.key.empty() && (edit.ctrl || edit.alt || edit.shift || edit.win || edit.key.size() > 1);
}

/// The keyboard shortcuts, each changeable: modifiers and a key. They are
/// registered when KaiwaLens starts, so Apply saves them and says to restart.
void drawHotkeys()
{
    static std::vector<std::pair<std::string, HotkeyEdit>> edits; // settings key, as being edited
    static std::vector<std::string> saved;                        // what each was when the tab was filled
    static bool restartNeeded = false;
    const auto entries = hotkeyEntries();
    if (edits.size() != entries.size())
    {
        edits.clear();
        saved.clear();
        for (const auto &entry : entries)
        {
            edits.emplace_back(entry.settingsKey, hotkeyEditOf(entry.current));
            saved.push_back(hotkeyTextOf(hotkeyEditOf(entry.current)));
        }
    }
    static const std::vector<std::string> kKeys = []
    {
        std::vector<std::string> keys;
        for (char c = 'A'; c <= 'Z'; ++c)
        {
            keys.emplace_back(1, c);
        }
        for (char c = '0'; c <= '9'; ++c)
        {
            keys.emplace_back(1, c);
        }
        for (int32_t n = 1; n <= 12; ++n)
        {
            keys.push_back("F" + std::to_string(n));
        }
        return keys;
    }();

    kaiwaSectionHeader(ui::tr("settings.hotkeys"));
    bool changed = false;
    bool valid = true;
    for (std::size_t i = 0; i < edits.size(); ++i)
    {
        HotkeyEdit &edit = edits[i].second;
        ImGui::PushID(static_cast<int32_t>(i));
        ImGui::TextWrapped("%s", ui::tr(entries[i].description));
        ImGui::Checkbox(ui::label("settings.hotkeys.ctrl"), &edit.ctrl);
        ImGui::SameLine();
        ImGui::Checkbox(ui::label("settings.hotkeys.alt"), &edit.alt);
        ImGui::SameLine();
        ImGui::Checkbox(ui::label("settings.hotkeys.shift"), &edit.shift);
        ImGui::SameLine();
        ImGui::Checkbox(ui::label("settings.hotkeys.win"), &edit.win);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
        if (ImGui::BeginCombo("##key", edit.key.c_str()))
        {
            for (const std::string &key : kKeys)
            {
                if (ImGui::Selectable(key.c_str(), key == edit.key))
                {
                    edit.key = key;
                }
            }
            ImGui::EndCombo();
        }
        const std::string text = hotkeyTextOf(edit);
        changed = changed || text != saved[i];
        bool problem = false;
        if (!hotkeyAllowed(edit))
        {
            kaiwaHint(ui::tr("settings.hotkeys.needs_modifier"));
            problem = true;
        }
        for (std::size_t j = 0; j < i && !problem; ++j)
        {
            if (hotkeyTextOf(edits[j].second) == text)
            {
                kaiwaHint(ui::tr("settings.hotkeys.conflict"));
                problem = true;
            }
        }
        valid = valid && !problem;
        ImGui::PopID();
        ImGui::Spacing();
    }

    ImGui::BeginDisabled(!changed || !valid);
    if (ImGui::Button(ui::label("settings.hotkeys.apply")))
    {
        auto &settings = Settings::SettingsManager::get();
        for (std::size_t i = 0; i < edits.size(); ++i)
        {
            saved[i] = hotkeyTextOf(edits[i].second);
            settings.setString(edits[i].first, saved[i]);
        }
        KaiwaUI::Tasks::saveSettings();
        restartNeeded = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(ui::label("settings.hotkeys.defaults")))
    {
        for (std::size_t i = 0; i < edits.size(); ++i)
        {
            edits[i].second = hotkeyEditOf(entries[i].defaultCombo);
        }
    }
    if (restartNeeded)
    {
        kaiwaHint(ui::tr("settings.hotkeys.restart"));
    }

    // The key held over a word while Auto Text Tracking is on: one modifier,
    // not a combination (spec 067), and applied at once.
    ImGui::Spacing();
    kaiwaSectionHeader(ui::tr("screen_text.lookup_key"));
    {
        struct Choice
        {
            const char *value;
            const char *label;
        };
        static const Choice kChoices[] = {{"Shift", "settings.hotkeys.shift"},
                                          {"Ctrl", "settings.hotkeys.ctrl"},
                                          {"Alt", "settings.hotkeys.alt"},
                                          {"Super", "settings.hotkeys.win"}};
        auto &settings = Settings::SettingsManager::get();
        if (!Kaiwa::Platform::Display::modifierHeld(Kaiwa::Platform::Display::Modifier::Shift).has_value())
        {
            // This desktop cannot say whether a key is held (Wayland): a key
            // to choose would never work. What does is the shortcut pressed
            // over a word (spec 067 D6), and a click on the word where the
            // desktop does not say where the pointer is.
            kaiwaHint(ui::fill("screen_text.lookup_key.shortcut",
                               {{"shortcut", settings.getString("hotkeys.screen_text_lookup_wayland", "Ctrl+Alt+Z")}}));
        }
        else
        {
            const std::string current = settings.getString("hotkeys.screen_text_lookup", "Shift");
            const Choice *shown = &kChoices[0];
            for (const Choice &c : kChoices)
            {
                if (current == c.value)
                {
                    shown = &c;
                }
            }
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
            if (ImGui::BeginCombo("##screen_text_lookup", ui::tr(shown->label)))
            {
                for (const Choice &c : kChoices)
                {
                    if (ImGui::Selectable(ui::tr(c.label), current == c.value))
                    {
                        settings.setString("hotkeys.screen_text_lookup", c.value);
                        KaiwaUI::Tasks::saveSettings();
                    }
                }
                ImGui::EndCombo();
            }
            kaiwaHint(ui::tr("screen_text.lookup_key.hint"));
        }
    }

    // Lens Mode (spec 068, contracts/interface.md): its key, what it draws,
    // and the card that opens when the pointer rests on a word. All applied
    // at once: the lens reads them again within half a second.
    ImGui::Spacing();
    kaiwaSectionHeader(ui::tr("screen_text.lens"));
    {
        struct Choice
        {
            const char *value;
            const char *label;
        };
        static const Choice kChoices[] = {
            {"Alt", "settings.hotkeys.alt"}, {"Ctrl", "settings.hotkeys.ctrl"}, {"Super", "settings.hotkeys.win"}};
        auto &settings = Settings::SettingsManager::get();
        const std::string lookup = settings.getString("hotkeys.screen_text_lookup", "Shift");
        const std::string current = settings.getString("hotkeys.screen_text_lens", "Alt");
        const Choice *shown = &kChoices[0];
        for (const Choice &c : kChoices)
        {
            if (current == c.value)
            {
                shown = &c;
            }
        }
        ImGui::TextUnformatted(ui::tr("screen_text.lens.key"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        if (ImGui::BeginCombo("##screen_text_lens", ui::tr(shown->label)))
        {
            for (const Choice &c : kChoices)
            {
                // Never the key that opens a card: one key, one meaning.
                ImGui::BeginDisabled(lookup == c.value);
                if (ImGui::Selectable(ui::tr(c.label), current == c.value))
                {
                    settings.setString("hotkeys.screen_text_lens", c.value);
                    KaiwaUI::Tasks::saveSettings();
                }
                ImGui::EndDisabled();
            }
            ImGui::EndCombo();
        }
        kaiwaHint(ui::tr(current == lookup ? "screen_text.lens.key.same" : "screen_text.lens.key.hint"));
        if (!Kaiwa::Platform::Display::modifierHeld(Kaiwa::Platform::Display::Modifier::Alt).has_value())
        {
            // This desktop cannot say whether a key is held (Wayland): a
            // shortcut shows the lens and hides it instead (spec 068 R3).
            kaiwaHint(ui::fill("screen_text.lens.shortcut",
                               {{"shortcut", settings.getString("hotkeys.screen_text_lens_wayland", "Ctrl+Alt+L")}}));
        }

        struct Layer
        {
            const char *setting;
            const char *label;
            bool fallback;
        };
        static const Layer kLayers[] = {
            {"ocr.screen_text.lens.furigana", "screen_text.lens.furigana", true},
            {"ocr.screen_text.lens.boundaries", "screen_text.lens.boundaries", true},
            {"ocr.screen_text.lens.familiarity", "screen_text.lens.familiarity", true},
            {"ocr.screen_text.lens.grammar", "screen_text.lens.grammar", false},
            {"ocr.screen_text.lens.hide_known_readings", "screen_text.lens.hide_known", false},
        };
        for (const Layer &layer : kLayers)
        {
            bool on = settings.getBool(layer.setting, layer.fallback);
            if (ImGui::Checkbox(ui::label(layer.label), &on))
            {
                settings.setBool(layer.setting, on);
                KaiwaUI::Tasks::saveSettings();
            }
        }

        // The card on hover (D3): how long the pointer rests first.
        int32_t rest = settings.getInt("ocr.screen_text.hover_ms", 500);
        ImGui::TextUnformatted(ui::tr("screen_text.hover"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        if (ImGui::SliderInt("##screen_text_hover", &rest, 200, 1500, ui::tr("screen_text.hover.ms")))
        {
            settings.setInt("ocr.screen_text.hover_ms", rest);
        }
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            KaiwaUI::Tasks::saveSettings();
        }
        kaiwaHint(ui::tr("screen_text.hover.hint"));
    }
}

/// Both screens are shown once and then never again by design, which makes
/// them impossible to reread and impossible to check. This is the way back.
void drawGettingStarted()
{
    if (!ImGui::CollapsingHeader(ui::label("settings.getting_started"), ImGuiTreeNodeFlags_DefaultOpen))
    {
        return;
    }
    // The tour takes this window; Settings is left (spec 031 TD-1).
    if (kaiwaSecondaryButton(ui::label("settings.show_tour")))
    {
        Tour::Window::startWhereLeft();
    }
    ImGui::SameLine();
    if (kaiwaSecondaryButton(ui::label("settings.whats_new")))
    {
        KaiwaUI::Welcome::showWhatsNew();
        kaiwaCurrentMode.store(KaiwaMode::Welcome, std::memory_order_relaxed);
    }
    // Each chapter of the tour, where the learner is in it, and the way
    // into it (spec 031 FR-016).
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
                ImGui::TextDisabled("%s", ui::fill("settings.tour.in_progress",
                                                   {{"index", ui::number(static_cast<int64_t>(state.step) + 1)},
                                                    {"count", ui::number(static_cast<int64_t>(chapter.steps.size()))}})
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

/// Licences & acknowledgements (#292). The dictionary data is CC BY-SA /
/// CC BY; EDRDG asks that applications using JMdict and KANJIDIC
/// acknowledge them visibly. This section is that acknowledgement - it is
/// not optional decoration.
void drawLicences()
{
    if (!ImGui::CollapsingHeader(ui::label("settings.licences")))
    {
        return;
    }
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
} // namespace

/// Hear's own settings (Ctrl+Alt+T while Hear is on, spec 066): the text size
/// at once, how long a line stays at once, the voice detector's from the next
/// line (it restarts the listening, which the note says).
void drawHearControls()
{
    auto &settings = Settings::SettingsManager::get();
    float fontPx = settings.getFloat("hear.font_px", 32.0f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    if (ImGui::SliderFloat(ui::label("hear.text_size"), &fontPx, 16.0f, 96.0f, "%.0f"))
    {
        settings.setFloat("hear.font_px", fontPx);
        KaiwaUI::Tasks::saveSettings();
    }
    kaiwaHint(ui::tr("hear.text_size.hint"));

    float lineSeconds = settings.getFloat("hear.line_seconds", 12.0f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    if (ImGui::SliderFloat(ui::label("hear.line_seconds"), &lineSeconds, 2.0f, 60.0f, "%.0f"))
    {
        settings.setFloat("hear.line_seconds", lineSeconds);
        KaiwaUI::Tasks::saveSettings();
    }
    kaiwaHint(ui::tr("hear.line_seconds.hint"));
    const int32_t rgb = settings.getInt("hear.text_color", 0xffffff);
    float color[3] = {static_cast<float>((rgb >> 16) & 255) / 255.0f, static_cast<float>((rgb >> 8) & 255) / 255.0f,
                      static_cast<float>(rgb & 255) / 255.0f};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::ColorEdit3(ui::label("hear.text_color"), color, ImGuiColorEditFlags_NoInputs))
    {
        const int32_t packed = (static_cast<int32_t>(color[0] * 255.0f + 0.5f) << 16) |
                               (static_cast<int32_t>(color[1] * 255.0f + 0.5f) << 8) |
                               static_cast<int32_t>(color[2] * 255.0f + 0.5f);
        settings.setInt("hear.text_color", packed);
        KaiwaUI::Tasks::saveSettings();
    }
    kaiwaHint(ui::tr("hear.text_color.hint"));

    float silence = settings.getFloat("hear.min_silence", 0.25f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    bool detectorChanged = false;
    if (ImGui::SliderFloat(ui::label("hear.closing_silence"), &silence, 0.1f, 0.8f, "%.2f"))
    {
        settings.setFloat("hear.min_silence", silence);
        KaiwaUI::Tasks::saveSettings();
    }
    detectorChanged = detectorChanged || ImGui::IsItemDeactivatedAfterEdit();
    kaiwaHint(ui::tr("hear.closing_silence.hint"));

    float threshold = settings.getFloat("hear.threshold", 0.5f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    if (ImGui::SliderFloat(ui::label("hear.sensitivity"), &threshold, 0.2f, 0.9f, "%.2f"))
    {
        settings.setFloat("hear.threshold", threshold);
        KaiwaUI::Tasks::saveSettings();
    }
    detectorChanged = detectorChanged || ImGui::IsItemDeactivatedAfterEdit();
    kaiwaHint(ui::tr("hear.sensitivity.hint"));

    float cardOpacity = settings.getFloat("hear.card_opacity", 0.65f) * 100.0f;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    if (ImGui::SliderFloat(ui::label("hear.card_opacity"), &cardOpacity, 30.0f, 100.0f, "%.0f%%"))
    {
        settings.setFloat("hear.card_opacity", cardOpacity / 100.0f);
        KaiwaUI::Tasks::saveSettings();
    }
    kaiwaHint(ui::tr("hear.card_opacity.hint"));

    float partial = settings.getFloat("hear.partial_seconds", 0.5f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    if (ImGui::SliderFloat(ui::label("hear.partial"), &partial, 0.0f, 1.5f,
                           partial <= 0.0f ? ui::tr("hear.partial.off") : "%.1f"))
    {
        settings.setFloat("hear.partial_seconds", partial);
        KaiwaUI::Tasks::saveSettings();
    }
    detectorChanged = detectorChanged || ImGui::IsItemDeactivatedAfterEdit();
    kaiwaHint(ui::tr("hear.partial.hint"));
    kaiwaHint(ui::tr("hear.restart_note"));
    if (detectorChanged)
    {
        KaiwaUI::WatchHearing::restart();
    }
}

void drawWatchReadingControls()
{
    RECORD_CALL();
    drawWatchVisuals();
}

void drawKaiwa_settingsWindow()
{
    RECORD_CALL();
    static bool initialized = false;
    static std::vector<DictionaryDisplayEntry> cachedDictionaries;
    static bool lastUpdateResultApplied = false;

    auto refreshDictionaries = []()
    {
        std::vector<DictionaryDisplayEntry> refreshed;
        auto dictionaryNames = Settings::getDictionaryNames();
        refreshed.reserve(dictionaryNames.size());
        for (const auto &name : dictionaryNames)
        {
            refreshed.push_back(DictionaryDisplayEntry{.name = name,
                                                       .enabled = Settings::isDictionaryEnabled(name),
                                                       .lastUpdate = Settings::getDictionaryLastUpdate(name),
                                                       .installed = std::nullopt});
        }
        cachedDictionaries = refreshed;
        KaiwaUI::Tasks::run(
            [entries = std::move(refreshed)]() mutable
            {
                using Probe = bool (*)();
                const std::pair<const char *, Probe> probes[] = {
                    {"jmdict", DictManagement::isJmDictEmpty},
                    {"kanjidict", DictManagement::isKanjiEmpty},
                    {"kanji_vg", DictManagement::isKanjiVGEmpty},
                    {"tatoeba", DictManagement::isTatoebaDictEmpty},
                    {"tatoeba_audio", DictManagement::isTatoebaAudioEmpty},
                    {"unidic", DictManagement::isUniDicEmpty},
                    {"jlpt", DictManagement::isJLPTdictEmpty},
                    {"wordnet_syn", DictManagement::isWordNetSynonymsEmpty},
                    {"conjugations", DictManagement::isConjugationsEmpty}};
                for (auto &entry : entries)
                {
                    for (const auto &[name, empty] : probes)
                    {
                        if (ui::slug(entry.name) == name)
                        {
                            entry.installed = !empty();
                            break;
                        }
                    }
                }
                KaiwaUI::Tasks::post(
                    [entries = std::move(entries)]
                    {
                        for (auto &entry : cachedDictionaries)
                        {
                            for (const auto &updated : entries)
                            {
                                if (entry.name == updated.name)
                                {
                                    entry.installed = updated.installed;
                                    break;
                                }
                            }
                        }
                    });
            });
    };

    if (!initialized)
    {
        refreshDictionaries();
        // Asked at start-up already; this covers a Settings opened before
        // that check ran (it runs once either way).
        startCorpusOfferCheck();
        initialized = true;
    }

    // A finished source build changes the "Last built" column.
    const DictionaryUpdateView updateView = getDictionaryUpdateView();
    if (!updateView.hasResult)
    {
        lastUpdateResultApplied = false;
    }
    else if (!lastUpdateResultApplied && !updateView.running)
    {
        refreshDictionaries();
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
    glfwSetWindowOpacity(overlayWindow, 1.0f);

    // Skip frame if framebuffer is in a transient invalid state
    {
        int32_t fbW = 0, fbH = 0, wW = 0, wH = 0;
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

    kaiwaPushFontScale(kBody * 1.5f);
    ImGui::TextUnformatted(ui::tr("settings.heading"));
    ImGui::PopFont();
    kaiwaPushFontScale(kBody);
    // The version, where a screenshot of Settings catches it: a bug report
    // then carries it without the reporter being asked to hover over the
    // tray (spec 017 T023).
    {
        const std::string version = ui::fill("settings.version", {{"version", KAIWA_VERSION}});
        const float right =
            ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(version.c_str()).x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), right));
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", version.c_str());
    }

    // One tab per responsibility (owner, 2026-10-02): what the window looks
    // like, the word card, the reading strip, text recognition, the
    // dictionaries, and help. The tabs share one scrolling area, named
    // outside the tab bar, so a setting keeps the same ID whichever tab
    // shows it; it goes back to the top when the tab changes. The bar
    // scrolls rather than cutting a label short (a translation is longer).
    struct Tab
    {
        const char *key;
        const char *id;
        void (*draw)(std::vector<DictionaryDisplayEntry> &);
    };
    static const Tab kTabs[] = {
        {ui::key("settings.tab.general"), "tab_general",
         [](std::vector<DictionaryDisplayEntry> &) { drawAppearance(); }},
        {ui::key("settings.tab.hotkeys"), "tab_hotkeys", [](std::vector<DictionaryDisplayEntry> &) { drawHotkeys(); }},
        {ui::key("settings.card"), "tab_card",
         [](std::vector<DictionaryDisplayEntry> &)
         {
             drawWordCard();
             drawAnki();
         }},
        {ui::key("settings.tab.watch"), "tab_watch", [](std::vector<DictionaryDisplayEntry> &) { drawReadingStrip(); }},
        {ui::key("settings.tab.hear"), "tab_hear", [](std::vector<DictionaryDisplayEntry> &) { drawHearing(); }},
        {ui::key("settings.recognition"), "tab_recognition",
         [](std::vector<DictionaryDisplayEntry> &) { drawTextRecognition(); }},
        {ui::key("settings.dictionaries"), "tab_dictionaries",
         [](std::vector<DictionaryDisplayEntry> &dictionaries) { drawDictionaries(dictionaries); }},
        {ui::key("settings.tab.help"), "tab_help",
         [](std::vector<DictionaryDisplayEntry> &)
         {
             drawGettingStarted();
             drawFolders();
             drawLicences();
         }},
    };
    static const char *shownTab = nullptr;
    const ImGuiID contentId = ImGui::GetID("SettingsContent");
    const float closeRow = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::BeginTabBar("##settings_tabs", ImGuiTabBarFlags_FittingPolicyScroll))
    {
        for (const Tab &tab : kTabs)
        {
            if (!ImGui::BeginTabItem(ui::label(tab.key, tab.id)))
            {
                continue;
            }
            const bool changed = shownTab != tab.id;
            shownTab = tab.id;
            const ImVec2 size(0.0f, std::max(ImGui::GetFontSize() * 4.0f, ImGui::GetContentRegionAvail().y - closeRow));
            if (ImGui::BeginChild(contentId, size, ImGuiChildFlags_None, ImGuiWindowFlags_None))
            {
                if (changed)
                {
                    ImGui::SetScrollY(0.0f);
                }
                tab.draw(cachedDictionaries);
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    if (kaiwaSecondaryButton(ui::label("settings.close")))
    {
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        glfwSetWindowOpacity(overlayWindow, 0.0f);
    }
    ImGui::PopFont();

    ImGui::End();
}
