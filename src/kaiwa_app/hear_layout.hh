/// @file hear_layout.hh
/// @brief Hear's sizing rules, apart from the drawing (spec 066 T012): what
/// the selection preview promises, and which sentences the transcript keeps.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace KaiwaUI::HearLayout
{

struct PreviewFit
{
    int32_t columns = 0; ///< the sample's words on one row
    int32_t rows = 0;    ///< rows of the strip in the area
};

/// What Hear's strip holds in a @p w x @p h area, by the strip's own rules
/// (`Strip::metrics`): each word takes its cell and the gap after it, a row
/// takes words while they fit inside the side padding (its first word always),
/// and rows of @p rowHeight stack inside the top and bottom padding.
/// @p cellWidths: the sample's words, each the wider of its glyphs and reading.
inline PreviewFit previewFit(const std::vector<float> &cellWidths, float tokenGap, float rowHeight, float padX,
                             float padY, float w, float h)
{
    PreviewFit fit;
    const float inner = std::max(0.0f, w - 2.0f * padX);
    float pen = 0.0f;
    for (const float cell : cellWidths)
    {
        const float width = std::max(0.0f, cell) + tokenGap;
        if (fit.columns > 0 && pen + width > inner)
        {
            break;
        }
        pen += width;
        ++fit.columns;
    }
    if (rowHeight > 0.0f)
    {
        fit.rows = std::max<int32_t>(0, static_cast<int32_t>(std::floor((h - 2.0f * padY) / rowHeight)));
    }
    return fit;
}

/// The oldest of @p count sentences to keep so that they and the newer ones
/// fit: the fewest dropped. @p fits(from) says whether sentences from..count-1
/// fit; fewer sentences never need more room, so it is found by halving.
/// @p count when none fits (the newest alone then turns pages of its own).
template <class Fits> std::size_t oldestKept(std::size_t count, Fits fits)
{
    std::size_t low = 0;
    std::size_t high = count; // dropping all of them always stands
    while (low < high)
    {
        const std::size_t middle = low + (high - low) / 2;
        if (fits(middle))
        {
            high = middle;
        }
        else
        {
            low = middle + 1;
        }
    }
    return low;
}

} // namespace KaiwaUI::HearLayout
