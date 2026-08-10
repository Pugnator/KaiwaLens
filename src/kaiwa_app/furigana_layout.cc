/**
 * @file furigana_layout.cc
 * @brief Ruby text layout (issue #289 §3).
 */

#include "furigana_layout.hpp"

#include <algorithm>

namespace KaiwaUI
{

RubyLayout layoutFurigana(const std::vector<Nihongo::FuriganaSegment> &segments, const MeasureText &measure,
                          float rubyScale, float lineGap, float baseHeight)
{
    RubyLayout layout;
    if (segments.empty() || !measure)
    {
        return layout;
    }

    // Height is reserved even when no segment carries a reading, so a kana-only
    // word does not jump up by a line relative to the word above it in a list.
    layout.height = baseHeight * (1.0f + rubyScale) + lineGap;

    float pen = 0.0f;
    for (const auto &segment : segments)
    {
        const float baseWidth = measure(segment.text, 1.0f);
        const float rubyWidth = segment.furigana.empty() ? 0.0f : measure(segment.furigana, rubyScale);
        const float column = (std::max)(baseWidth, rubyWidth);

        RubySegment placed;
        placed.base = segment.text;
        placed.ruby = segment.furigana;
        // Centre both within the column. When the ruby is the wider of the two
        // this shifts the BASE right, which is correct — the kanji should sit
        // under the middle of its reading, not at the left edge of it.
        placed.baseX = pen + (column - baseWidth) * 0.5f;
        placed.rubyX = segment.furigana.empty() ? placed.baseX : pen + (column - rubyWidth) * 0.5f;
        placed.advance = column;

        layout.segments.push_back(std::move(placed));
        pen += column;
    }

    layout.width = pen;
    return layout;
}

} // namespace KaiwaUI
