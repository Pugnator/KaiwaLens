/**
 * @file tour_panels.cc
 * @brief The pretend desktop's own furniture (spec 031 T033-T035). See the
 *        header.
 *
 * Nothing here changes anything real: the menu opens nothing, the search
 * asks no dictionary, the Settings switches move only the pretend screen
 * (US4 scenario 3). The words are the real screens' own phrases.
 */

#include "tour_panels.hh"

#include "kaiwa_theme.hh"
#include "misc/cpp/imgui_stdlib.h"
#include "tour/tour_views.hh"
#include "ui_text.hh"

#include <algorithm>
#include <cfloat>

namespace ui = KaiwaUI::Text;

namespace Tour
{

namespace
{
// The bars and the panels on the canvas [H].
constexpr float kTaskbarHeight = 56.0f;
constexpr float kTopBarHeight = 34.0f;
constexpr CanvasRect kSearch{{240.0f, 140.0f}, {1040.0f, 640.0f}};
constexpr CanvasRect kSettings{{240.0f, 90.0f}, {1040.0f, 720.0f}};
constexpr float kPanelTextSize = 15.0f;

ImU32 colour(const ImVec4 &c, float alpha = 1.0f)
{
    return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

CanvasRect canvasRectOf(const Canvas &canvas, ImVec2 min, ImVec2 max)
{
    return {canvas.toCanvas(min), canvas.toCanvas(max)};
}

void place(SceneGeometry &geometry, const Canvas &canvas, const char *part)
{
    geometry.parts[part] = canvasRectOf(canvas, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

/// A pretend window's frame on the desktop, its body a child region the
/// caller draws into; false when the child is clipped away.
bool beginPanel(const char *id, const Canvas &canvas, const CanvasRect &at)
{
    const ImVec2 min = canvas.toScreen(at.min);
    const ImVec2 max = canvas.toScreen(at.max);
    ImGui::SetCursorScreenPos(min);
    const KaiwaPalette &palette = kaiwaTheme();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.ground);
    const bool open = ImGui::BeginChild(id, ImVec2(max.x - min.x, max.y - min.y),
                                        ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    ImGui::PushFont(nullptr, std::max(9.0f, kPanelTextSize * canvas.scale));
    return open;
}

void endPanel()
{
    ImGui::PopFont();
    ImGui::EndChild();
}

/// KaiwaLens's icon, as a small shape (no letter: a letter would be text).
void drawIcon(ImDrawList *draw, ImVec2 centre, float size, const KaiwaPalette &palette)
{
    const float half = size * 0.5f;
    draw->AddRectFilled(ImVec2(centre.x - half, centre.y - half), ImVec2(centre.x + half, centre.y + half),
                        colour(palette.accent), size * 0.22f);
    draw->AddCircle(ImVec2(centre.x - size * 0.06f, centre.y - size * 0.06f), size * 0.22f, colour(palette.accentInk),
                    0, std::max(1.0f, size * 0.08f));
    draw->AddLine(ImVec2(centre.x + size * 0.1f, centre.y + size * 0.1f),
                  ImVec2(centre.x + size * 0.28f, centre.y + size * 0.28f), colour(palette.accentInk),
                  std::max(1.0f, size * 0.09f));
}
} // namespace

void drawTrayArea(const PretendScreen &screen, const Canvas &canvas, TrayPlace where, SceneGeometry &geometry,
                  std::vector<LearnerAct> &acts)
{
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const KaiwaPalette &palette = kaiwaTheme();
    const bool bottom = where == TrayPlace::TaskbarCorner;
    const float barHeight = bottom ? kTaskbarHeight : kTopBarHeight;
    const CanvasRect bar = bottom ? CanvasRect{{0.0f, kCanvasHeight - barHeight}, {kCanvasWidth, kCanvasHeight}}
                                  : CanvasRect{{0.0f, 0.0f}, {kCanvasWidth, barHeight}};
    const ImVec4 barColour = where == TrayPlace::TopBar ? ImVec4(0.08f, 0.08f, 0.09f, 1.0f) : palette.surface;
    draw->AddRectFilled(canvas.toScreen(bar.min), canvas.toScreen(bar.max), colour(barColour));
    draw->AddLine(canvas.toScreen(bottom ? bar.min : CanvasPoint{bar.min.x, bar.max.y}),
                  canvas.toScreen(bottom ? CanvasPoint{bar.max.x, bar.min.y} : bar.max), colour(palette.line));

    // The icon, near the bar's right end, with room for a clock beside it.
    const float iconSize = barHeight * 0.6f;
    const CanvasPoint iconCentre{kCanvasWidth - 110.0f, (bar.min.y + bar.max.y) * 0.5f};
    const ImVec2 iconMin = canvas.toScreen({iconCentre.x - iconSize * 0.6f, iconCentre.y - iconSize * 0.6f});
    const ImVec2 iconMax = canvas.toScreen({iconCentre.x + iconSize * 0.6f, iconCentre.y + iconSize * 0.6f});
    ImGui::SetCursorScreenPos(iconMin);
    if (ImGui::InvisibleButton("##tour_tray_icon", ImVec2(iconMax.x - iconMin.x, iconMax.y - iconMin.y)))
    {
        acts.push_back({Event::TrayIconClicked, {}});
    }
    geometry.parts["tray.icon"] = canvasRectOf(canvas, iconMin, iconMax);
    drawIcon(draw, canvas.toScreen(iconCentre), iconSize * canvas.scale, palette);

    if (!screen.trayMenuOpen)
    {
        return;
    }
    // The menu, opening away from the bar, with the real menu's own items.
    const float menuWidth = 300.0f;
    const float menuHeight = 200.0f;
    const CanvasRect menu = bottom ? CanvasRect{{kCanvasWidth - 60.0f - menuWidth, bar.min.y - menuHeight - 8.0f},
                                                {kCanvasWidth - 60.0f, bar.min.y - 8.0f}}
                                   : CanvasRect{{kCanvasWidth - 60.0f - menuWidth, bar.max.y + 8.0f},
                                                {kCanvasWidth - 60.0f, bar.max.y + 8.0f + menuHeight}};
    if (beginPanel("##tour_tray_menu", canvas, menu))
    {
        if (ImGui::Selectable(ui::label("tray.settings")))
        {
            acts.push_back({Event::SettingsOpened, {}});
        }
        place(geometry, canvas, "tray.settings");
        // The rest are shown as the menu shows them, and do nothing here.
        ImGui::Selectable(ui::label("tray.anki"));
        ImGui::Selectable(ui::label("tray.check_updates"));
        ImGui::Separator();
        ImGui::Selectable(ui::label("tray.exit"));
    }
    endPanel();
}

void drawSearch(const PretendScreen &screen, const Canvas &canvas, const ScreenContext &context,
                SceneGeometry &geometry, ScreenDrawState &state, std::vector<LearnerAct> &acts)
{
    const MockSet &set = *context.set;
    if (beginPanel("##tour_search", canvas, kSearch))
    {
        kaiwaSectionHeader(ui::tr("dictionary.search"), 1.0f);
        ImGui::SetNextItemWidth(-1.0f);
        // A demonstration types too: while it plays, the field shows what
        // the screen holds; otherwise it is the learner's.
        if (context.demo != nullptr)
        {
            state.searchText = screen.searchText;
        }
        if (ImGui::InputText("##tour_search_field", &state.searchText))
        {
            acts.push_back({Event::SearchTyped, state.searchText});
        }
        place(geometry, canvas, "search.field");
        ImGui::Spacing();
        for (const std::string &id : screen.searchResults)
        {
            const MockWord *word = set.word(id);
            if (word == nullptr)
            {
                continue;
            }
            ImGui::TextUnformatted(word->dictionaryForm.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%s", word->reading.c_str());
            const auto meanings = word->meanings.find(context.language);
            const auto &list = meanings != word->meanings.end() ? meanings->second : word->meanings.at("en");
            if (!list.empty())
            {
                ImGui::SameLine();
                ImGui::TextUnformatted(list.front().c_str());
            }
            ImGui::Separator();
        }
        if (!screen.searchText.empty() && screen.searchResults.empty())
        {
            ImGui::TextDisabled("%s", ui::tr("tour.search.no_result"));
        }
    }
    endPanel();
}

void drawSettings(const PretendScreen &screen, const Canvas &canvas, const ScreenContext &context,
                  SceneGeometry &geometry, ScreenDrawState &state, std::vector<LearnerAct> &acts)
{
    if (beginPanel("##tour_settings", canvas, kSettings))
    {
        ImGui::TextUnformatted(ui::tr("settings.heading"));
        ImGui::Separator();
        kaiwaSectionHeader(ui::tr("settings.appearance"), 1.0f);
        // The theme: the pretend screen's own (US4 scenario 3).
        ImGui::TextUnformatted(ui::tr("settings.theme"));
        ImGui::SameLine();
        ImGui::BeginGroup();
        if (ImGui::RadioButton(ui::label("settings.theme.light"), !screen.pretendDark) && screen.pretendDark)
        {
            acts.push_back({Event::SettingsThemeSwitched, {}});
        }
        ImGui::SameLine();
        if (ImGui::RadioButton(ui::label("settings.theme.dark"), screen.pretendDark) && !screen.pretendDark)
        {
            acts.push_back({Event::SettingsThemeSwitched, {}});
        }
        ImGui::EndGroup();
        place(geometry, canvas, "settings.theme");
        ImGui::Checkbox(ui::label("settings.strip.enabled"), &state.stripSwitch);

        // Label-value pairs in a table, as the real Settings set them.
        kaiwaSectionHeader(ui::tr("settings.dictionaries"), 1.0f);
        if (ImGui::BeginTable("##tour_dictionaries", 2, ImGuiTableFlags_SizingFixedFit))
        {
            kaiwaLabelValue(ui::tr("settings.dictionaries.sources"), "kaiwalens.org");
            ImGui::EndTable();
        }

        // The shortcuts, listed as the real Settings list them: they are
        // changed in the settings file, not here.
        kaiwaSectionHeader(ui::tr("settings.hotkeys"), 1.0f);
        if (ImGui::BeginTable("##tour_shortcuts", 2, ImGuiTableFlags_SizingFixedFit))
        {
            for (const auto &[shortcut, what] : context.shortcuts)
            {
                kaiwaLabelValue(ui::tr(what.c_str()), shortcut);
            }
            ImGui::EndTable();
        }
        place(geometry, canvas, "settings.shortcuts");
    }
    endPanel();
}

} // namespace Tour
