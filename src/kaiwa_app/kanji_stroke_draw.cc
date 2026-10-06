/**
 * @file kanji_stroke_draw.cc
 * @brief Drawing a kanji from its strokes (spec 031 T013). See the header.
 */

#include "kanji_stroke_draw.hh"

#include <cstdint>
#include <algorithm>
#include <cfloat>
#include <cstdio>

namespace KaiwaUI
{
namespace
{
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
/// @p visible is what to draw of @p strokes - all of them, or a playback
/// position's partial drawing; colours and number places come from the whole.
void renderStrokes(ImDrawList *draw, ImVec2 origin, float size, const std::vector<Nihongo::KanjiStroke> &strokes,
                   const std::vector<Nihongo::KanjiStroke> &visible, bool showOrder, float numberPx)
{
    const float scale = size / Nihongo::kKanjiVgViewBox;
    // KanjiVG authors strokes for a 3px pen on a 109px canvas; keep that
    // ratio so small renders do not become hairlines.
    const float thickness = (std::max)(1.5f, 3.0f * scale);

    // Faint canvas outline, so an empty margin reads as part of the widget.
    draw->AddRect(origin, ImVec2(origin.x + size, origin.y + size), ImGui::GetColorU32(ImGuiCol_Border));

    std::vector<ImVec2> scratch;
    for (std::size_t s = 0; s < visible.size(); ++s)
    {
        const auto &stroke = visible[s];
        scratch.clear();
        scratch.reserve(stroke.points.size());
        for (const auto &p : stroke.points)
        {
            scratch.emplace_back(origin.x + p.x * scale, origin.y + p.y * scale);
        }
        draw->AddPolyline(scratch.data(), static_cast<int32_t>(scratch.size()),
                          strokeColour(s, strokes.size(), showOrder), ImDrawFlags_None, thickness);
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
        for (std::size_t s = 0; s < visible.size() && s < centres.size(); ++s)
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

bool drawKanjiStrokes(const std::vector<Nihongo::KanjiStroke> &strokes, float size, bool showOrder, double strokesDone)
{
    if (strokes.empty() || size <= 0.0f)
    {
        return false;
    }
    // Numbers sized to the canvas, not to the card's font: at the font's
    // size a number was a fifth of a small canvas and pushed off it. [H] a
    // sixth of the canvas, 11 px at least (an eighth, tried first, was too
    // small to read on the card).
    const float numberPx = std::clamp(size * 0.16f, 11.0f, (std::max)(11.0f, ImGui::GetFontSize() * 0.6f));
    if (strokesDone >= 0.0)
    {
        const auto visible = Nihongo::partialStrokes(strokes, strokesDone);
        renderStrokes(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), size, strokes, visible, showOrder,
                      numberPx);
    }
    else
    {
        renderStrokes(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), size, strokes, strokes, showOrder,
                      numberPx);
    }
    ImGui::Dummy(ImVec2(size, size));
    return true;
}

void drawKanjiZoom(const std::vector<Nihongo::KanjiStroke> &strokes, ImVec2 cellMin, ImVec2 withinMin, ImVec2 withinMax)
{
    if (strokes.empty())
    {
        return;
    }
    // As large as the space allows, up to [H] 360 px: at the card's 110 px
    // a kanji of twenty strokes and more was lines and numbers on top of
    // each other (field report, 鶴 on the card, 2026-09-29).
    const float margin = 8.0f;
    const float width = withinMax.x - withinMin.x;
    const float height = withinMax.y - withinMin.y;
    const float size = (std::min)({360.0f, width - 2.0f * margin, height - 2.0f * margin});
    if (size < 120.0f)
    {
        return;
    }
    // Over the small diagram, moved in as far as the space needs.
    const ImVec2 lo(withinMin.x + margin, withinMin.y + margin);
    const ImVec2 hi(withinMax.x - margin - size, withinMax.y - margin - size);
    const ImVec2 origin(std::clamp(cellMin.x, lo.x, (std::max)(lo.x, hi.x)),
                        std::clamp(cellMin.y, lo.y, (std::max)(lo.y, hi.y)));
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    const float pad = 10.0f;
    const float rounding = 8.0f;
    draw->AddRectFilled(ImVec2(origin.x - pad, origin.y - pad), ImVec2(origin.x + size + pad, origin.y + size + pad),
                        ImGui::GetColorU32(ImGuiCol_PopupBg), rounding);
    draw->AddRect(ImVec2(origin.x - pad, origin.y - pad), ImVec2(origin.x + size + pad, origin.y + size + pad),
                  ImGui::GetColorU32(ImGuiCol_Border), rounding, 0, 1.5f);
    renderStrokes(draw, origin, size, strokes, strokes, /*showOrder=*/true,
                  (std::max)(15.0f, ImGui::GetFontSize() * 0.75f));
}

} // namespace KaiwaUI
