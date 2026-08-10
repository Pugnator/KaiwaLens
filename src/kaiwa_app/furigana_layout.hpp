/**
 * @file furigana_layout.hpp
 * @brief Ruby text layout, independent of any renderer (issue #289 §3).
 *
 * Nihongo::distributeFurigana decides which reading belongs to which run of
 * the surface. This decides where each of those goes on screen.
 *
 * Kept apart from the ImGui call so the arithmetic can be tested without a GL
 * context: the caller supplies a text-measuring function, and gets back
 * positions. That measuring function is `ImGui::CalcTextSize` in the app and a
 * stub in the tests.
 */

#pragma once

#include "nihongo/furigana.hpp"

#include <functional>
#include <string>
#include <vector>

namespace KaiwaUI
{

/// One segment placed on a two-line ruby run.
struct RubySegment
{
    std::string base;     ///< Surface text, drawn on the lower line.
    std::string ruby;     ///< Reading above it; empty when the base needs none.
    float baseX = 0.0f;   ///< X of the base text, relative to the run's origin.
    float rubyX = 0.0f;   ///< X of the ruby text; equals baseX when there is none.
    float advance = 0.0f; ///< Width this segment consumes.
};

struct RubyLayout
{
    std::vector<RubySegment> segments;
    float width = 0.0f;  ///< Total run width.
    float height = 0.0f; ///< Ruby line + gap + base line.
};

/// Measures a UTF-8 string's width in pixels at a given scale.
using MeasureText = std::function<float(const std::string &, float scale)>;

/**
 * @brief Place @p segments as ruby over base text.
 *
 * A segment is as wide as the wider of its two strings, so a long reading
 * over a single kanji ((食[た]) is fine, but 生[う] over a kanji whose reading
 * is four kana widens the column rather than overlapping its neighbour. Both
 * strings are then centred within that width, which is what makes the ruby sit
 * over the characters it belongs to rather than drifting left.
 *
 * @param segments  Output of Nihongo::distributeFurigana.
 * @param measure   Text measurement at a given scale.
 * @param rubyScale Ruby size relative to the base, conventionally about half.
 * @param lineGap   Vertical space between the ruby and base lines.
 * @param baseHeight Height of one base-size line.
 */
RubyLayout layoutFurigana(const std::vector<Nihongo::FuriganaSegment> &segments, const MeasureText &measure,
                          float rubyScale, float lineGap, float baseHeight);

} // namespace KaiwaUI
