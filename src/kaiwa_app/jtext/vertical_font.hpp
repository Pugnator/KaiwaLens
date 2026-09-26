/**
 * @file vertical_font.hpp
 * @brief How each character of a font stands in a column: the font's own
 *        vertical glyph, turned or upright, its advance and top bearing
 *        (spec 025, research R12). No ImGui.
 *
 * The browser's rule, from the two sources it uses: Unicode's vertical
 * orientation (vertical_orientation.hpp) says upright, turned, or
 * "transformed"; for everything not turned, the font's `vert` feature gives
 * the designed vertical glyph where there is one; `vmtx` gives its advance
 * down the column and where its top sits. A turned character advances by
 * its horizontal width, as the browser sets it.
 *
 * The designed glyphs mostly have no codepoint, so each gets an alias in
 * the Private Use Area (aliases()); ImGui draws an alias like any character
 * once the font is loaded with them (ImFontConfig::GlyphAliases).
 */
#pragma once

#include "font_tables.hpp"
#include "jtext_layout.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace JText
{

class VerticalFont
{
  public:
    /// From the font's bytes; nullopt when they are not a font. Aliases are
    /// numbered from @p aliasBase, skipping any code point the font maps.
    static std::optional<VerticalFont> read(std::span<const uint8_t> bytes, uint32_t aliasBase = 0xE000);

    /// How @p codepoint stands in a column.
    VerticalGlyph glyph(uint32_t codepoint) const;

    /// @p utf8 with the font's Japanese forms (`locl`) in a row, as a browser
    /// sets lang="ja" text: the em dash as the full-width bar, the quotes in
    /// their Japanese design - each written as its alias. Unchanged when
    /// nothing in it has a Japanese form.
    std::string japaneseForms(std::string_view utf8) const;

    /// Alias code point -> glyph index, sorted by code point.
    const std::vector<std::pair<uint32_t, uint16_t>> &aliases() const
    {
        return aliases_;
    }

    /// The em as a fraction of ImGui's size (which is the hhea line).
    float emOfSize() const;
    /// The em box's centre line below the line's top, as a fraction of the size:
    /// where a turned glyph's middle goes.
    float emCentreOfSize() const;

    const FontTables &tables() const
    {
        return tables_;
    }

  private:
    FontTables tables_;
    std::vector<std::pair<uint32_t, uint16_t>> aliases_;
    std::unordered_map<uint16_t, uint32_t> aliasOf_; ///< glyph -> its alias
};

} // namespace JText
