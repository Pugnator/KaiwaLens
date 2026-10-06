/**
 * @file tour_screen.cc
 * @brief Drawing the pretend screen (spec 031 T018, T019, T021). See the
 *        header.
 */

#include "tour_screen.hh"

#include "kaiwa_theme.hh"
#include "metrics/profiler.hh"
#include "reading_strip_window.hh"
#include "tour/tour_panels.hh"
#include "tour/tour_views.hh"
#include "ui_text.hh"

#include <cstdint>
#include <algorithm>
#include <cfloat>
#include <optional>

namespace ui = KaiwaUI::Text;

namespace Tour
{

namespace
{
// The pretend document's place on the canvas, and its text [H].
constexpr CanvasRect kDocument{{60.0f, 80.0f}, {690.0f, 640.0f}};
constexpr float kTitleBar = 40.0f;
constexpr CanvasPoint kFirstLine{110.0f, 190.0f};
constexpr float kLineStep = 96.0f;
constexpr float kTextSize = 42.0f;
// The pretend video player, and where its subtitle and the reading line sit.
constexpr CanvasRect kPlayer{{60.0f, 50.0f}, {1220.0f, 560.0f}};
constexpr float kSubtitleSize = 40.0f;
constexpr float kSubtitleFromBottom = 70.0f;
constexpr CanvasRect kStrip{{160.0f, 590.0f}, {1120.0f, 770.0f}};
// The pretend card, beside the text as the real one opens beside a capture.
constexpr CanvasRect kCard{{720.0f, 60.0f}, {1250.0f, 740.0f}};

ImU32 colour(const ImVec4 &c, float alpha = 1.0f)
{
    return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

ImVec4 mix(const ImVec4 &a, const ImVec4 &b, float t)
{
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t};
}

CanvasRect canvasRectOf(const Canvas &canvas, ImVec2 min, ImVec2 max)
{
    return {canvas.toCanvas(min), canvas.toCanvas(max)};
}

CanvasRect normalised(CanvasPoint a, CanvasPoint b)
{
    return {{std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)}};
}

/// The frame of the pretend desktop: a bezel, a wallpaper, and the pretend
/// document window with the page on it.
void drawDesktop(ImDrawList *draw, const Canvas &canvas, const KaiwaPalette &palette)
{
    const ImVec2 min = canvas.toScreen({0.0f, 0.0f});
    const ImVec2 max = canvas.toScreen({kCanvasWidth, kCanvasHeight});
    const float rounding = 18.0f * canvas.scale;
    draw->AddRectFilled(min, max, colour(mix(palette.surfaceAlt, palette.accent, 0.12f)), rounding);
    draw->AddRect(min, max, colour(palette.line), rounding, 0, std::max(2.0f, 6.0f * canvas.scale));
}

void drawDocument(ImDrawList *draw, const Canvas &canvas, const KaiwaPalette &palette)
{
    const ImVec2 min = canvas.toScreen(kDocument.min);
    const ImVec2 max = canvas.toScreen(kDocument.max);
    const float rounding = 8.0f * canvas.scale;
    draw->AddRectFilled(min, max, colour(palette.surface), rounding);
    draw->AddRectFilled(min, ImVec2(max.x, min.y + kTitleBar * canvas.scale), colour(palette.surfaceAlt), rounding,
                        ImDrawFlags_RoundCornersTop);
    draw->AddRect(min, max, colour(palette.line), rounding);
    for (int32_t i = 0; i < 3; ++i)
    {
        const ImVec2 dot(min.x + (22.0f + 20.0f * static_cast<float>(i)) * canvas.scale,
                         min.y + kTitleBar * 0.5f * canvas.scale);
        draw->AddCircleFilled(dot, 6.0f * canvas.scale, colour(palette.line));
    }
}

/// The page's lines, drawn and measured: their rectangles, and where each
/// word of each line falls (for a demonstration to point at).
void drawPage(ImDrawList *draw, const Canvas &canvas, const KaiwaPalette &palette, const MockSet &set,
              SceneGeometry &geometry)
{
    ImFont *font = ImGui::GetFont();
    const float size = kTextSize * canvas.scale;
    geometry.textLines.clear();
    geometry.words.clear();
    for (std::size_t i = 0; i < set.page.size(); ++i)
    {
        const MockLine &line = set.page[i];
        const ImVec2 at = canvas.toScreen({kFirstLine.x, kFirstLine.y + kLineStep * static_cast<float>(i)});
        draw->AddText(font, size, at, colour(palette.ink), line.text.c_str());
        const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.text.c_str());
        geometry.textLines.push_back(canvasRectOf(canvas, at, ImVec2(at.x + extent.x, at.y + extent.y)));
        std::size_t from = 0;
        for (const MockToken &token : line.tokens)
        {
            const std::size_t found = line.text.find(token.surface, from);
            if (found == std::string::npos)
            {
                continue;
            }
            const std::string before = line.text.substr(0, found);
            const float x0 = font->CalcTextSizeA(size, FLT_MAX, 0.0f, before.c_str()).x;
            const float x1 = x0 + font->CalcTextSizeA(size, FLT_MAX, 0.0f, token.surface.c_str()).x;
            geometry.words.push_back(
                {token.word, canvasRectOf(canvas, ImVec2(at.x + x0, at.y), ImVec2(at.x + x1, at.y + extent.y))});
            from = found + token.surface.size();
        }
    }
}

/// The box being drawn, by the learner or the demonstration, as the
/// capture overlay draws it: an accent outline over a faint fill.
void drawBox(ImDrawList *draw, const Canvas &canvas, const KaiwaPalette &palette, CanvasRect box)
{
    const ImVec2 min = canvas.toScreen(box.min);
    const ImVec2 max = canvas.toScreen(box.max);
    draw->AddRectFilled(min, max, colour(palette.accent, 0.12f));
    draw->AddRect(min, max, colour(palette.accent), 0.0f, 0, std::max(1.5f, 2.5f * canvas.scale));
}

/// The pretend pointer: an arrow, so a demonstration's hand is visible
/// and nobody takes it for their own pointer.
void drawPointer(ImDrawList *draw, const Canvas &canvas, const KaiwaPalette &palette, CanvasPoint at, bool pressed)
{
    const float s = canvas.scale * 1.4f;
    const ImVec2 tip = canvas.toScreen(at);
    const ImVec2 points[] = {tip,
                             {tip.x, tip.y + 22.0f * s},
                             {tip.x + 6.0f * s, tip.y + 17.0f * s},
                             {tip.x + 10.0f * s, tip.y + 26.0f * s},
                             {tip.x + 14.0f * s, tip.y + 24.0f * s},
                             {tip.x + 10.0f * s, tip.y + 15.0f * s},
                             {tip.x + 17.0f * s, tip.y + 15.0f * s}};
    draw->AddConcavePolyFilled(points, 7, colour(palette.ink));
    draw->AddPolyline(points, 7, colour(palette.surface), ImDrawFlags_Closed, std::max(1.0f, 1.5f * s));
    if (pressed)
    {
        draw->AddCircle(tip, 12.0f * s, colour(palette.accent), 0, 2.0f * s);
    }
}

/// The shortcut being pressed, as key caps at the top of the canvas.
void drawChord(ImDrawList *draw, const Canvas &canvas, const KaiwaPalette &palette, const std::string &text)
{
    if (text.empty())
    {
        return;
    }
    ImFont *font = ImGui::GetFont();
    const float size = 34.0f * canvas.scale;
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str());
    const float pad = 16.0f * canvas.scale;
    const ImVec2 centre = canvas.toScreen({kCanvasWidth * 0.5f, 40.0f});
    const ImVec2 min(centre.x - extent.x * 0.5f - pad, centre.y - pad * 0.5f);
    const ImVec2 max(centre.x + extent.x * 0.5f + pad, centre.y + extent.y + pad * 0.5f);
    draw->AddRectFilled(min, max, colour(palette.accent), 8.0f * canvas.scale);
    draw->AddText(font, size, ImVec2(min.x + pad, min.y + pad * 0.5f), colour(palette.accentInk), text.c_str());
}

void drawNotice(ImDrawList *draw, const Canvas &canvas, const KaiwaPalette &palette, const char *text)
{
    ImFont *font = ImGui::GetFont();
    const float size = 28.0f * canvas.scale;
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    const ImVec2 centre = canvas.toScreen({(kDocument.min.x + kDocument.max.x) * 0.5f, kDocument.max.y - 50.0f});
    const float pad = 12.0f * canvas.scale;
    const ImVec2 min(centre.x - extent.x * 0.5f - pad, centre.y - extent.y * 0.5f - pad);
    const ImVec2 max(centre.x + extent.x * 0.5f + pad, centre.y + extent.y * 0.5f + pad);
    draw->AddRectFilled(min, max, colour(palette.surfaceAlt), 6.0f * canvas.scale);
    draw->AddRect(min, max, colour(palette.line), 6.0f * canvas.scale);
    draw->AddText(font, size, ImVec2(min.x + pad, min.y + pad), colour(palette.ink), text);
}

/// The pretend player: a dark frame with a picture's worth of shade, the
/// current subtitle near its foot, measured for the box and the demonstration.
void drawVideo(ImDrawList *draw, const Canvas &canvas, const KaiwaPalette &palette, const PretendScreen &screen,
               const MockSet &set, SceneGeometry &geometry)
{
    const ImVec2 min = canvas.toScreen(kPlayer.min);
    const ImVec2 max = canvas.toScreen(kPlayer.max);
    const float rounding = 10.0f * canvas.scale;
    const ImU32 top = ImGui::GetColorU32(ImVec4(0.18f, 0.22f, 0.30f, 1.0f));
    const ImU32 bottom = ImGui::GetColorU32(ImVec4(0.06f, 0.07f, 0.10f, 1.0f));
    draw->AddRectFilledMultiColor(min, max, top, top, bottom, bottom);
    draw->AddRect(min, max, colour(palette.line), rounding, 0, std::max(1.5f, 3.0f * canvas.scale));
    // A play mark and a progress bar, so it reads as a video at a glance.
    const ImVec2 bar0(min.x + 30.0f * canvas.scale, max.y - 22.0f * canvas.scale);
    const ImVec2 bar1(max.x - 30.0f * canvas.scale, bar0.y + 5.0f * canvas.scale);
    draw->AddRectFilled(bar0, bar1, ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.25f)), 2.0f);
    const float progress = set.subtitles.empty()
                               ? 0.0f
                               : static_cast<float>(screen.subtitle + 1) / static_cast<float>(set.subtitles.size());
    draw->AddRectFilled(bar0, ImVec2(bar0.x + (bar1.x - bar0.x) * progress, bar1.y), colour(palette.accent), 2.0f);

    geometry.textLines.clear();
    geometry.words.clear();
    if (set.subtitles.empty())
    {
        return;
    }
    const MockLine &line = set.subtitles[static_cast<std::size_t>(screen.subtitle) % set.subtitles.size()];
    ImFont *font = ImGui::GetFont();
    const float size = kSubtitleSize * canvas.scale;
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.text.c_str());
    const ImVec2 at((min.x + max.x - extent.x) * 0.5f, max.y - kSubtitleFromBottom * canvas.scale - extent.y);
    const float shadow = std::max(1.0f, 2.0f * canvas.scale);
    draw->AddText(font, size, ImVec2(at.x + shadow, at.y + shadow), ImGui::GetColorU32(ImVec4(0, 0, 0, 0.8f)),
                  line.text.c_str());
    draw->AddText(font, size, at, ImGui::GetColorU32(ImVec4(1, 1, 1, 1)), line.text.c_str());
    geometry.textLines.push_back(canvasRectOf(canvas, at, ImVec2(at.x + extent.x, at.y + extent.y)));
}

/// The real reading line, following the pretend video's subtitle.
void drawStrip(const PretendScreen &screen, const Canvas &canvas, const ScreenContext &context, SceneGeometry &geometry,
               std::vector<LearnerAct> &acts)
{
    const MockSet &set = *context.set;
    if (set.subtitles.empty())
    {
        return;
    }
    const MockLine &subtitle = set.subtitles[static_cast<std::size_t>(screen.subtitle) % set.subtitles.size()];
    const KaiwaUI::Strip::Line line = stripLineOf(set, subtitle);
    const ImVec2 min = canvas.toScreen(kStrip.min);
    const ImVec2 max = canvas.toScreen(kStrip.max);
    ImGui::PushFont(nullptr, std::max(9.0f, 22.0f * canvas.scale));
    const KaiwaUI::Strip::Rect want = KaiwaUI::Strip::desiredSize(line, max.x - min.x);
    const ImVec2 size(std::min(want.w, max.x - min.x), std::min(want.h, max.y - min.y));
    const ImVec2 at((min.x + max.x - size.x) * 0.5f, min.y);
    ImGui::SetCursorScreenPos(at);
    const KaiwaPalette &palette = kaiwaTheme();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.ground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    if (ImGui::BeginChild("##tour_strip", size, ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        const KaiwaUI::Strip::Hover hover = KaiwaUI::Strip::draw(line);
        if (hover.token >= 0 && static_cast<std::size_t>(hover.token) < subtitle.tokens.size())
        {
            acts.push_back({Event::WordPointed, subtitle.tokens[static_cast<std::size_t>(hover.token)].word});
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopFont();
    geometry.parts["strip"] = canvasRectOf(canvas, at, ImVec2(at.x + size.x, at.y + size.y));
}

/// The real popups over the page's lines.
void drawPopups(const Canvas &canvas, const ScreenContext &context, const SceneGeometry &geometry,
                ScreenDrawState &state, std::vector<LearnerAct> &acts)
{
    const MockSet &set = *context.set;
    std::vector<KaiwaUI::Popups::Model> models;
    for (std::size_t i = 0; i < set.page.size() && i < geometry.textLines.size(); ++i)
    {
        const ImVec2 min = canvas.toScreen(geometry.textLines[i].min);
        const ImVec2 max = canvas.toScreen(geometry.textLines[i].max);
        const float pad = 4.0f;
        models.push_back(popupOf(set.page[i], {static_cast<int32_t>(min.x - pad), static_cast<int32_t>(min.y - pad),
                                               static_cast<int32_t>(max.x + pad), static_cast<int32_t>(max.y + pad)}));
    }
    KaiwaUI::Popups::Sink sink;
    sink.pointed = [&set, &acts](const PopupInteraction::Word &word)
    {
        for (const MockLine &line : set.page)
        {
            if (const std::string id = wordIdAt(line, word.text); !id.empty())
            {
                acts.push_back({Event::WordPointed, id});
                return;
            }
        }
    };
    sink.clicked = sink.pointed;
    KaiwaUI::Popups::drawSet(models, ImVec2(0.0f, 0.0f), 0.92f, sink, state.popups);
}

KaiwaUI::Card::Page pageOf(CardPage page)
{
    switch (page)
    {
    case CardPage::Kanji:
        return KaiwaUI::Card::Page::Kanji;
    case CardPage::Examples:
        return KaiwaUI::Card::Page::Examples;
    case CardPage::Word:
        break;
    }
    return KaiwaUI::Card::Page::Word;
}

/// The real card's body, for the mock word, in a pretend card window.
void drawCard(const PretendScreen &screen, const Canvas &canvas, const ScreenContext &context, ScreenDrawState &state,
              SceneGeometry &geometry, std::vector<LearnerAct> &acts)
{
    const MockSet &set = *context.set;
    const MockWord *word = set.word(*screen.cardWord);
    if (word == nullptr)
    {
        return;
    }
    KaiwaUI::Card::View view = cardViewOf(set, word->id, context.language,
                                          word->inflection.empty() ? std::string() : ui::tr(word->inflection.c_str()));
    view.speaking = screen.speaking(context.now);

    KaiwaUI::Card::Sink sink;
    const std::string wordId = word->id;
    sink.pageOpened = [&acts, wordId](KaiwaUI::Card::Page page)
    {
        if (page == KaiwaUI::Card::Page::Word)
        {
            acts.push_back({Event::CardOpened, wordId}); // back to the word's own page
        }
        else if (page == KaiwaUI::Card::Page::Kanji)
        {
            acts.push_back({Event::KanjiPageOpened, {}});
        }
        else if (page == KaiwaUI::Card::Page::Examples)
        {
            acts.push_back({Event::ExamplesOpened, {}});
        }
    };
    sink.pitchPointed = [&acts] { acts.push_back({Event::PitchPointed, {}}); };
    sink.strokesPointed = [&acts] { acts.push_back({Event::StrokesPointed, {}}); };
    sink.hear = [&acts] { acts.push_back({Event::HearItClicked, {}}); };

    // The page the pretend screen says is open: a demonstration opens it too.
    state.card.page = pageOf(screen.cardPage);

    const ImVec2 min = canvas.toScreen(kCard.min);
    const ImVec2 max = canvas.toScreen(kCard.max);
    // What a demonstration shows by pointing: the explanation, the enlarged
    // diagram - kept inside the pretend card, as the real one is kept
    // inside the window.
    view.explainPitch = screen.pitchShown;
    view.zoomKanji = screen.strokesEnlarged ? 0 : -1;
    view.zoomWithinSet = true;
    view.zoomWithinMin = min;
    view.zoomWithinMax = max;
    sink.placed = [&canvas, &geometry](const char *part, ImVec2 partMin, ImVec2 partMax)
    { geometry.parts[part] = {canvas.toCanvas(partMin), canvas.toCanvas(partMax)}; };
    ImGui::SetCursorScreenPos(min);
    const KaiwaPalette &palette = kaiwaTheme();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.ground);
    if (ImGui::BeginChild("##tour_card", ImVec2(max.x - min.x, max.y - min.y), ImGuiChildFlags_Borders))
    {
        // The real card in a smaller picture: its type scaled with the
        // canvas, to the size at which the card's lines fit the pretend card
        // as the real ones fit the real card [H] (checked on the captures).
        constexpr float kCardTextSize = 16.0f;
        ImGui::PushFont(nullptr, std::max(9.0f, kCardTextSize * canvas.scale));
        KaiwaUI::Card::drawBody(view, state.card, sink);
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}
} // namespace

std::vector<LearnerAct> drawScreen(const PretendScreen &screen, const Canvas &canvas, const ScreenContext &context,
                                   SceneGeometry &geometry, ScreenDrawState &state)
{
    RECORD_CALL();
    std::vector<LearnerAct> acts;
    if (context.set == nullptr)
    {
        return acts;
    }
    // The pretend screen in its own theme, which its Settings may switch;
    // the learner's own is back before anything else draws (research R10).
    const bool learnerDark = kaiwaThemeMode() == KaiwaThemeMode::Dark;
    std::optional<KaiwaUI::ScopedPalette> pretendTheme;
    if (screen.pretendDark != learnerDark)
    {
        pretendTheme.emplace(screen.pretendDark ? KaiwaThemeMode::Dark : KaiwaThemeMode::Light);
    }
    const KaiwaPalette &palette = kaiwaTheme();
    ImDrawList *draw = ImGui::GetWindowDrawList();

    // The canvas takes the learner's pointer: a press on it starts a box.
    ImGui::SetCursorScreenPos(canvas.origin);
    // Under everything on the pretend screen: what is drawn over it (the
    // icon, a menu, a field) takes the pointer first.
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##tour_canvas", canvas.size());
    const bool canvasActive = ImGui::IsItemActive();
    const bool canvasReleased = ImGui::IsItemDeactivated();
    const CanvasPoint mouse = canvas.toCanvas(ImGui::GetMousePos());

    drawDesktop(draw, canvas, palette);
    geometry.parts.clear();
    if (screen.scene == Scene::Page)
    {
        drawDocument(draw, canvas, palette);
        drawPage(draw, canvas, palette, *context.set, geometry);
    }
    else if (screen.scene == Scene::Video)
    {
        drawVideo(draw, canvas, palette, screen, *context.set, geometry);
    }
    else
    {
        geometry.textLines.clear();
        geometry.words.clear();
    }
    geometry.rest = {kCanvasWidth * 0.5f, kCanvasHeight * 0.92f};
    geometry.known = true;

    // Capture, or Watch: the screen dims and waits for a box (as the overlay
    // does). Over the page's text it recognises words; over the subtitle,
    // Watch starts following it.
    if (screen.captureArmed || screen.watchArmed)
    {
        draw->AddRectFilled(canvas.toScreen({0.0f, 0.0f}), canvas.toScreen({kCanvasWidth, kCanvasHeight}),
                            colour(ImVec4(0.0f, 0.0f, 0.0f, 1.0f), 0.28f), 18.0f * canvas.scale);
        if (canvasActive && !state.dragging)
        {
            state.dragging = true;
            state.dragFrom = mouse;
        }
        if (state.dragging)
        {
            drawBox(draw, canvas, palette, normalised(state.dragFrom, mouse));
        }
        if (state.dragging && canvasReleased)
        {
            state.dragging = false;
            const CanvasRect box = normalised(state.dragFrom, mouse);
            const bool overText = std::any_of(geometry.textLines.begin(), geometry.textLines.end(),
                                              [&box](const CanvasRect &line) { return box.intersects(line); });
            // A click is not a box.
            if (box.max.x - box.min.x > 8.0f && box.max.y - box.min.y > 8.0f)
            {
                if (screen.watchArmed)
                {
                    acts.push_back({overText ? Event::SubtitleBoxDrawn : Event::BoxMissedText, {}});
                }
                else
                {
                    acts.push_back({overText ? Event::BoxOverText : Event::BoxMissedText, {}});
                }
            }
        }
    }
    else
    {
        state.dragging = false;
    }

    // The demonstration's box, while its pointer drags.
    if (context.demo != nullptr && context.demo->pressed)
    {
        if (!state.demoPressed)
        {
            state.demoPressed = true;
            state.demoDragFrom = context.demo->pointer;
        }
        drawBox(draw, canvas, palette, normalised(state.demoDragFrom, context.demo->pointer));
    }
    else
    {
        state.demoPressed = false;
    }

    if (screen.nothingRecognised)
    {
        drawNotice(draw, canvas, palette, ui::tr("tour.screen.nothing_found"));
    }
    if (screen.popupsShown && screen.scene == Scene::Page)
    {
        drawPopups(canvas, context, geometry, state, acts);
    }
    if (screen.stripFollowing && screen.scene == Scene::Video)
    {
        drawStrip(screen, canvas, context, geometry, acts);
    }
    if (screen.scene == Scene::Desktop)
    {
        if (screen.searchOpen)
        {
            drawSearch(screen, canvas, context, geometry, state, acts);
        }
        if (screen.settingsOpen)
        {
            drawSettings(screen, canvas, context, geometry, state, acts);
        }
        drawTrayArea(screen, canvas, context.trayPlace, geometry, acts);
    }
    if (screen.cardWord)
    {
        drawCard(screen, canvas, context, state, geometry, acts);
    }

    // On top of everything: the demonstration's hand and keys.
    if (context.demo != nullptr)
    {
        ImDrawList *front = ImGui::GetForegroundDrawList();
        if (!context.demo->chord.empty() && context.shortcutText)
        {
            drawChord(front, canvas, palette, context.shortcutText(context.demo->chord));
        }
        drawPointer(front, canvas, palette, context.demo->pointer, context.demo->pressed);
    }
    return acts;
}

} // namespace Tour
