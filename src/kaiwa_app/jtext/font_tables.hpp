/**
 * @file font_tables.hpp
 * @brief The OpenType tables vertical text needs, read from the font's bytes
 *        (spec 025, research R12).
 *
 * ImGui maps codepoints to glyphs and stops there. A browser setting a
 * column also reads the font's `vert` substitutions - a designed vertical
 * glyph for 「, ー, 〜, っ and 380 more, most with no codepoint of their own -
 * and its `vmtx`, where each glyph's advance down a column and its top
 * bearing are. This reads exactly those: cmap (formats 4 and 12), GSUB
 * `vert` and `locl` (single substitutions, lookup types 1 and 7) as a shaper
 * selects them for Japanese - the `kana` script's `JAN ` language system -
 * vhea/vmtx, hmtx, head, hhea, OS/2. Nothing else, and nothing from ImGui, so cpp_tests hold it
 * against fontTools' reading of the same file
 * (tests/data/jtext/font-vertical-expect.txt, tools/check_vertical_forms.py).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace JText
{

/// A glyph's vertical metrics, in font units.
struct VerticalMetrics
{
    uint16_t advance = 0;   ///< Down a column.
    int16_t topBearing = 0; ///< From the vertical origin down to the glyph's top (its yMax).
};

class FontTables
{
  public:
    /// The tables of the TrueType/OpenType font in @p bytes; nullopt when it
    /// is not one or lacks cmap. The bytes are not kept.
    static std::optional<FontTables> read(std::span<const uint8_t> bytes);

    /// The glyph @p codepoint maps to, 0 for none.
    uint16_t glyphOf(uint32_t codepoint) const;

    /// The `vert` substitute of @p glyph, 0 for none: the feature's lookups
    /// applied in order, as a shaper does.
    uint16_t verticalOf(uint16_t glyph) const;

    /// The Japanese `locl` substitute of @p glyph, 0 for none - what a
    /// browser applies to `lang="ja"` text before anything else: the em dash
    /// becomes the full-width bar (U+2015's glyph), an em long.
    uint16_t localizedOf(uint16_t glyph) const;
    const std::vector<std::pair<uint16_t, uint16_t>> &localizedSubstitutions() const
    {
        return loclList_;
    }

    /// hmtx: @p glyph's horizontal advance, in font units.
    uint16_t horizontalAdvance(uint16_t glyph) const;

    /// Every `vert` substitution, source to final substitute, by source.
    const std::vector<std::pair<uint16_t, uint16_t>> &verticalSubstitutions() const
    {
        return vertList_;
    }

    /// vmtx for @p glyph; without vmtx, one em and the typo ascender minus
    /// nothing (topBearing 0) - the caller then has no better answer.
    VerticalMetrics verticalMetrics(uint16_t glyph) const;
    bool hasVerticalMetrics() const
    {
        return !vmtx_.empty();
    }

    uint16_t glyphCount() const
    {
        return glyphCount_;
    }
    uint16_t unitsPerEm() const
    {
        return unitsPerEm_;
    }
    int16_t ascender() const ///< hhea: what ImGui sizes a line by, with descender.
    {
        return ascender_;
    }
    int16_t descender() const
    {
        return descender_;
    }
    int16_t typoAscender() const ///< OS/2: the ideographic em box's top and bottom.
    {
        return typoAscender_;
    }
    int16_t typoDescender() const
    {
        return typoDescender_;
    }

  private:
    struct Range
    {
        uint32_t first = 0;
        uint32_t last = 0;
        uint32_t glyph = 0; ///< format 12: glyph of `first`
    };

    uint16_t unitsPerEm_ = 1000;
    uint16_t glyphCount_ = 0;
    int16_t ascender_ = 0;
    int16_t descender_ = 0;
    int16_t typoAscender_ = 0;
    int16_t typoDescender_ = 0;
    /// cmap as sorted ranges: format 12 groups directly; format 4 segments
    /// expanded to one range per run of consecutive glyphs.
    std::vector<Range> cmap_;
    std::unordered_map<uint16_t, uint16_t> vert_;
    std::vector<std::pair<uint16_t, uint16_t>> vertList_;
    std::unordered_map<uint16_t, uint16_t> locl_;
    std::vector<std::pair<uint16_t, uint16_t>> loclList_;
    std::vector<VerticalMetrics> vmtx_;
    std::vector<uint16_t> hmtx_;
};

} // namespace JText
