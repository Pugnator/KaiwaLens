/**
 * @file kanji_stroke_widget.cc
 * @brief ImGui half of the kanji stroke renderer (#194).
 */

#include "kanji_stroke_widget.hh"

#include "imgui.h"
#include "kaiwa_app.hh"
#include "kaiwa_snippet.hh"
#include "nihongo/kanji_strokes.hh"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <vector>

namespace KaiwaUI
{
namespace
{
/// Strokes per codepoint, parsed once. The render loop asks every frame,
/// so hits must be cheap — but an EMPTY answer is not cached forever: a
/// kanji first drawn while the corpus was mid-rebuild used to be blank for
/// the rest of the session, because the permanent negative cache pinned the
/// "no strokes" answer from a database that did not have its KanjiVG rows
/// yet. Empties now retry on a timer, so the cells heal themselves a couple
/// of seconds after the data lands. UI-thread only, like every ImGui call.
struct CachedStrokes
{
    std::vector<Nihongo::KanjiStroke> strokes;
    double retryAfter = 0.0; ///< meaningful only while strokes is empty
};

std::unordered_map<uint32_t, CachedStrokes> &strokeCache()
{
    static std::unordered_map<uint32_t, CachedStrokes> cache;
    return cache;
}

const std::vector<Nihongo::KanjiStroke> &strokesFor(uint32_t codepoint)
{
    auto &cache = strokeCache();
    const double now = ImGui::GetTime();
    if (const auto it = cache.find(codepoint); it != cache.end())
    {
        if (!it->second.strokes.empty() || now < it->second.retryAfter)
        {
            return it->second.strokes;
        }
    }

    CachedStrokes entry;
    // Held only for the query; parsing happens outside the lock (#328).
    Search::KanjiStrokePaths paths;
    {
        auto search = SnippetProcessor::get().lockSearch();
        if (search && search->graph)
        {
            paths = search->graph->stroke_paths_for_code_point(codepoint);
        }
    }
    if (!paths.d.empty())
    {
        entry.strokes = Nihongo::buildKanjiStrokes(paths.d, paths.type);
    }
    else
    {
        // A short leash, not a long one: the 2s heal was visible in the
        // field — the table kanji sat as a font glyph before its strokes
        // arrived. A retry is one cheap indexed query; a quarter second
        // keeps the heal invisible while still not hammering a corpus
        // that is mid-rebuild.
        entry.retryAfter = now + 0.25;
    }
    return (cache[codepoint] = std::move(entry)).strokes;
}

/// Stroke-order palette: early strokes cool, late strokes warm, so the eye
/// reads the writing direction without the numbers. Colours chosen against
/// the dark theme the app ships with.
ImU32 strokeColour(std::size_t index, std::size_t total, bool showOrder)
{
    if (!showOrder || total <= 1)
    {
        return ImGui::GetColorU32(ImGuiCol_Text);
    }
    const float t = static_cast<float>(index) / static_cast<float>(total - 1);
    // Sky blue -> orange, matching the token palette in the OCR popups.
    const ImVec4 from(0.53f, 0.81f, 0.98f, 1.0f);
    const ImVec4 to(1.00f, 0.70f, 0.31f, 1.0f);
    return ImGui::GetColorU32(
        ImVec4(from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t, 1.0f));
}
/// The strokes and, with @p showOrder, their numbers, on @p draw in the
/// square at @p origin of edge @p size. The numbers are @p numberPx high.
void renderStrokes(ImDrawList *draw, ImVec2 origin, float size, const std::vector<Nihongo::KanjiStroke> &strokes,
                   bool showOrder, float numberPx);
} // namespace

bool drawKanjiStrokes(uint32_t codepoint, float size, bool showOrder)
{
    const auto &strokes = strokesFor(codepoint);
    if (strokes.empty() || size <= 0.0f)
    {
        return false;
    }
    // Numbers sized to the canvas, not to the card's font: at the font's
    // size a number was a fifth of a small canvas and pushed off it. [H] a
    // sixth of the canvas, 11 px at least (an eighth, tried first, was too
    // small to read on the card).
    const float numberPx = std::clamp(size * 0.16f, 11.0f, (std::max)(11.0f, ImGui::GetFontSize() * 0.6f));
    renderStrokes(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), size, strokes, showOrder, numberPx);
    ImGui::Dummy(ImVec2(size, size));
    return true;
}

void drawKanjiZoom(uint32_t codepoint, ImVec2 cellMin)
{
    const auto &strokes = strokesFor(codepoint);
    if (strokes.empty())
    {
        return;
    }
    // As large as the window allows, up to [H] 360 px: at the card's 110 px
    // a kanji of twenty strokes and more was lines and numbers on top of
    // each other (field report, 鶴 on the card, 2026-09-29).
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const float margin = 8.0f;
    const float size = (std::min)({360.0f, viewport->WorkSize.x - 2.0f * margin, viewport->WorkSize.y - 2.0f * margin});
    if (size < 120.0f)
    {
        return;
    }
    // Over the small diagram, moved in as far as the window needs.
    const ImVec2 lo(viewport->WorkPos.x + margin, viewport->WorkPos.y + margin);
    const ImVec2 hi(viewport->WorkPos.x + viewport->WorkSize.x - margin - size,
                    viewport->WorkPos.y + viewport->WorkSize.y - margin - size);
    const ImVec2 origin(std::clamp(cellMin.x, lo.x, (std::max)(lo.x, hi.x)),
                        std::clamp(cellMin.y, lo.y, (std::max)(lo.y, hi.y)));
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    const float pad = 10.0f;
    const float rounding = 8.0f;
    draw->AddRectFilled(ImVec2(origin.x - pad, origin.y - pad), ImVec2(origin.x + size + pad, origin.y + size + pad),
                        ImGui::GetColorU32(ImGuiCol_PopupBg), rounding);
    draw->AddRect(ImVec2(origin.x - pad, origin.y - pad), ImVec2(origin.x + size + pad, origin.y + size + pad),
                  ImGui::GetColorU32(ImGuiCol_Border), rounding, 0, 1.5f);
    renderStrokes(draw, origin, size, strokes, /*showOrder=*/true, (std::max)(15.0f, ImGui::GetFontSize() * 0.75f));
}

namespace
{
void renderStrokes(ImDrawList *draw, ImVec2 origin, float size, const std::vector<Nihongo::KanjiStroke> &strokes,
                   bool showOrder, float numberPx)
{
    const float scale = size / Nihongo::kKanjiVgViewBox;
    // KanjiVG authors strokes for a 3px pen on a 109px canvas; keep that
    // ratio so small renders do not become hairlines.
    const float thickness = (std::max)(1.5f, 3.0f * scale);

    // Faint canvas outline, so an empty margin reads as part of the widget.
    draw->AddRect(origin, ImVec2(origin.x + size, origin.y + size), ImGui::GetColorU32(ImGuiCol_Border));

    std::vector<ImVec2> scratch;
    for (std::size_t s = 0; s < strokes.size(); ++s)
    {
        const auto &stroke = strokes[s];
        scratch.clear();
        scratch.reserve(stroke.points.size());
        for (const auto &p : stroke.points)
        {
            scratch.emplace_back(origin.x + p.x * scale, origin.y + p.y * scale);
        }
        draw->AddPolyline(scratch.data(), static_cast<int>(scratch.size()), strokeColour(s, strokes.size(), showOrder),
                          ImDrawFlags_None, thickness);
    }

    if (showOrder)
    {
        // Numbers drawn after every stroke so no line covers them, each
        // beside its pen-down point in the clear space behind the stroke
        // (placeStrokeNumbers).
        const float textPx = numberPx;
        const float radius = 0.5f * textPx * (strokes.size() >= 10 ? 1.0f : 0.8f) / scale;
        const auto centres = Nihongo::placeStrokeNumbers(strokes, radius);
        ImFont *font = ImGui::GetFont();
        for (std::size_t s = 0; s < strokes.size() && s < centres.size(); ++s)
        {
            char label[24];
            (void)std::snprintf(label, sizeof(label), "%zu", s + 1);
            const ImVec2 extent = font->CalcTextSizeA(textPx, FLT_MAX, 0.0f, label);
            const ImVec2 at(origin.x + centres[s].x * scale - extent.x * 0.5f,
                            origin.y + centres[s].y * scale - extent.y * 0.5f);
            draw->AddText(font, textPx, at, ImGui::GetColorU32(ImGuiCol_TextDisabled), label);
        }
    }
}
} // namespace

int drawKanjiStrokePicker(uint32_t codepoint, float size, std::vector<char> &selected)
{
    const auto &strokes = strokesFor(codepoint);
    if (strokes.empty() || size <= 0.0f)
    {
        return 0;
    }
    selected.resize(strokes.size(), 0);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *draw = ImGui::GetWindowDrawList();
    const float scale = size / Nihongo::kKanjiVgViewBox;
    const float thickness = (std::max)(2.0f, 3.0f * scale);

    // One invisible button owns the whole canvas, so clicks here never
    // fall through to whatever is behind the quiz.
    ImGui::InvisibleButton("##strokePicker", ImVec2(size, size));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked();
    const ImVec2 mouse = ImGui::GetMousePos();

    // The stroke under the mouse: nearest polyline within a finger-sized
    // reach. Distance to segments, not points — a long straight stroke
    // has few points.
    int hot = -1;
    if (hovered)
    {
        float best = (std::max)(10.0f, thickness * 2.5f);
        for (std::size_t s = 0; s < strokes.size(); ++s)
        {
            const auto &points = strokes[s].points;
            for (std::size_t i = 0; i + 1 < points.size(); ++i)
            {
                const ImVec2 a(origin.x + points[i].x * scale, origin.y + points[i].y * scale);
                const ImVec2 b(origin.x + points[i + 1].x * scale, origin.y + points[i + 1].y * scale);
                const ImVec2 ab(b.x - a.x, b.y - a.y);
                const float lenSq = ab.x * ab.x + ab.y * ab.y;
                float t = lenSq <= 0.0f ? 0.0f : ((mouse.x - a.x) * ab.x + (mouse.y - a.y) * ab.y) / lenSq;
                t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
                const float dx = mouse.x - (a.x + ab.x * t);
                const float dy = mouse.y - (a.y + ab.y * t);
                const float dist = std::sqrt(dx * dx + dy * dy);
                if (dist < best)
                {
                    best = dist;
                    hot = static_cast<int>(s);
                }
            }
        }
    }
    if (clicked && hot >= 0)
    {
        selected[static_cast<std::size_t>(hot)] = selected[static_cast<std::size_t>(hot)] ? 0 : 1;
    }

    draw->AddRect(origin, ImVec2(origin.x + size, origin.y + size), ImGui::GetColorU32(ImGuiCol_Border));

    const ImU32 plain = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImU32 gold = ImGui::GetColorU32(ImVec4(0.85f, 0.66f, 0.22f, 1.0f));
    const ImU32 bright = ImGui::GetColorU32(ImGuiCol_Text);
    std::vector<ImVec2> scratch;
    for (std::size_t s = 0; s < strokes.size(); ++s)
    {
        scratch.clear();
        scratch.reserve(strokes[s].points.size());
        for (const auto &p : strokes[s].points)
        {
            scratch.emplace_back(origin.x + p.x * scale, origin.y + p.y * scale);
        }
        const bool isSel = selected[s] != 0;
        const bool isHot = static_cast<int>(s) == hot;
        const ImU32 colour = isSel ? gold : (isHot ? bright : plain);
        draw->AddPolyline(scratch.data(), static_cast<int>(scratch.size()), colour, ImDrawFlags_None,
                          isSel || isHot ? thickness * 1.35f : thickness);
    }
    return static_cast<int>(strokes.size());
}

void drawKanjiLens(uint32_t codepoint, ImVec2 cellMin, float cellSize, float lensSize, float zoom)
{
    const auto &strokes = strokesFor(codepoint);
    if (strokes.empty() || cellSize <= 0.0f)
    {
        return;
    }

    const ImVec2 mouse = ImGui::GetMousePos();
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    const float half = lensSize * 0.5f;
    const ImVec2 lensMin(mouse.x - half, mouse.y - half);
    const ImVec2 lensMax(mouse.x + half, mouse.y + half);
    const float rounding = lensSize * 0.18f;

    draw->AddRectFilled(lensMin, lensMax, ImGui::GetColorU32(ImGuiCol_PopupBg), rounding);
    draw->PushClipRect(lensMin, lensMax, true);

    // The magnification is a similarity transform about the cursor: the
    // stroke point under the mouse stays under the mouse, everything else
    // spreads out by @p zoom — which is what makes it feel like glass
    // rather than a second, bigger picture.
    const float cellScale = cellSize / Nihongo::kKanjiVgViewBox;
    const float thickness = (std::max)(1.5f, 3.0f * cellScale * zoom);
    std::vector<ImVec2> scratch;
    for (const auto &stroke : strokes)
    {
        scratch.clear();
        scratch.reserve(stroke.points.size());
        for (const auto &p : stroke.points)
        {
            const float cellX = cellMin.x + p.x * cellScale;
            const float cellY = cellMin.y + p.y * cellScale;
            scratch.emplace_back(mouse.x + (cellX - mouse.x) * zoom, mouse.y + (cellY - mouse.y) * zoom);
        }
        draw->AddPolyline(scratch.data(), static_cast<int>(scratch.size()), ImGui::GetColorU32(ImGuiCol_Text),
                          ImDrawFlags_None, thickness);
    }

    draw->PopClipRect();
    draw->AddRect(lensMin, lensMax, ImGui::GetColorU32(ImGuiCol_Border), rounding, 0, 2.0f);
}

} // namespace KaiwaUI
