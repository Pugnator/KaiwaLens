/**
 * @file vertical_forms.hpp
 * @brief The glyphs whose vertical rendering differs from their horizontal
 *        one, and what to do for each (spec 025, data-model.md).
 *
 * ImGui maps codepoints to glyphs and applies no OpenType feature, so the
 * font's own `vert` table is out of reach. What is in reach: Unicode's
 * vertical presentation forms (U+FE10-FE19, U+FE30-FE4F), all of which the
 * bundled font has, for brackets, punctuation, dashes and ellipses; a quarter
 * turn for the two marks that have no such form (the long-vowel mark and the
 * wave dash); and an offset for small kana. tools/check_vertical_forms.py
 * holds this table against the font file.
 */
#pragma once

#include <cstdint>

namespace JText
{

enum class VerticalForm
{
    None,       ///< Drawn as in horizontal text.
    Substitute, ///< Drawn as another codepoint (a vertical presentation form).
    Rotate,     ///< The horizontal glyph turned a quarter turn clockwise.
    Offset,     ///< Drawn in place, shifted up and right within its cell (small kana).
    Keep        ///< Listed to say so: already vertical, unchanged.
};

struct VerticalFormEntry
{
    VerticalForm form = VerticalForm::None;
    uint32_t substitute = 0; ///< For Substitute: the codepoint to draw.
};

/// The table's answer for @p codepoint; None for everything not listed.
VerticalFormEntry verticalForm(uint32_t codepoint);

/// The offset for the Offset class, as a fraction of the cell: [H] 0.1 em
/// up and to the right, as printed Japanese places small kana.
constexpr float kSmallKanaOffset = 0.1f;

/// Where the bundled font's ideographic em box starts, in em above the
/// baseline: OS/2 sTypoAscender 880 of 1000 units, the em box's bottom at the
/// BASE table's ideographic baseline, -120. A column cell IS that em box, so
/// a glyph is drawn with its em box's top on the cell's top.
/// tools/check_vertical_forms.py holds this against the font file.
constexpr float kEmBoxTop = 0.88f;

} // namespace JText
