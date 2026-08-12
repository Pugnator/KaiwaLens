/**
 * @file kanji_stroke_widget.cc
 * @brief ImGui half of the kanji stroke renderer (#194).
 */

#include "kanji_stroke_widget.hpp"

#include "imgui.h"
#include "kaiwa_app.hpp"
#include "kaiwa_snippet.hpp"
#include "nihongo/kanji_strokes.hpp"

#include <cstdio>
#include <unordered_map>
#include <vector>

namespace KaiwaUI
{
namespace
{
/// Strokes per codepoint, parsed once. The render loop asks every frame and
/// the answer never changes while the app runs — same reasoning as the
/// first-run cache (#337), and this one additionally avoids a DB query and
/// an SVG parse per frame. UI-thread only, like every ImGui call here.
std::unordered_map<uint32_t, std::vector<Nihongo::KanjiStroke>> &strokeCache()
{
    static std::unordered_map<uint32_t, std::vector<Nihongo::KanjiStroke>> cache;
    return cache;
}

const std::vector<Nihongo::KanjiStroke> &strokesFor(uint32_t codepoint)
{
    auto &cache = strokeCache();
    if (const auto it = cache.find(codepoint); it != cache.end())
    {
        return it->second;
    }

    std::vector<Nihongo::KanjiStroke> strokes;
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
        strokes = Nihongo::buildKanjiStrokes(paths.d, paths.type);
    }
    return cache.emplace(codepoint, std::move(strokes)).first->second;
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
} // namespace

bool drawKanjiStrokes(uint32_t codepoint, float size, bool showOrder)
{
    const auto &strokes = strokesFor(codepoint);
    if (strokes.empty() || size <= 0.0f)
    {
        return false;
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *draw = ImGui::GetWindowDrawList();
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
        // Numbers drawn after every stroke so no line covers them. At the
        // pen-down point, nudged up-left the way KanjiVG's own diagrams do.
        for (std::size_t s = 0; s < strokes.size(); ++s)
        {
            const auto &p0 = strokes[s].points.front();
            char label[8];
            std::snprintf(label, sizeof(label), "%zu", s + 1);
            const ImVec2 at(origin.x + p0.x * scale - ImGui::GetFontSize() * 0.45f,
                            origin.y + p0.y * scale - ImGui::GetFontSize() * 0.55f);
            draw->AddText(nullptr, ImGui::GetFontSize() * 0.55f, at, ImGui::GetColorU32(ImGuiCol_TextDisabled), label);
        }
    }

    ImGui::Dummy(ImVec2(size, size));
    return true;
}

} // namespace KaiwaUI
