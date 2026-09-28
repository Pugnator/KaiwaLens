/**
 * @file glyph_alias_loader.hh
 * @brief ImGui widened, through its own extension point: a font loader that
 *        can draw any glyph of the font, not only those a codepoint maps to
 *        (spec 025, research R12).
 *
 * ImGui turns a codepoint into a glyph in exactly one place, its font
 * loader. This loader is ImGui's stock stb_truetype one with one addition:
 * a list of ALIASES - codepoints the font leaves unmapped, each standing for
 * a glyph by index - so the font's designed vertical glyphs (its `vert`
 * substitutes, most of which have no codepoint) are drawn like any other
 * character. And a character the font lacks that has no ink - a thin or
 * narrow no-break space, a zero-width space, a direction mark - is drawn as
 * the nothing it is (a space of Unicode's named width, or zero width), not
 * as the missing-glyph mark. Every other codepoint goes to the stock loader untouched. It is
 * installed per font (ImFontConfig::FontLoader), so the vendored ImGui, an
 * upstream submodule, carries no patch.
 */
#pragma once

#include "imgui.h"

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace JText
{

/// Make @p config's font load through the alias loader, with @p aliases
/// (codepoint -> glyph index, sorted by codepoint) for the font whose bytes
/// are @p fontBytes - the same pointer later handed to AddFontFromMemoryTTF.
/// The aliases are copied and kept for the life of the process. They belong
/// to the font, not the atlas: every atlas loading the same bytes sees them,
/// and an empty @p aliases leaves any already registered in place.
void useGlyphAliases(ImFontConfig &config, std::span<const uint8_t> fontBytes,
                     const std::vector<std::pair<uint32_t, uint16_t>> &aliases);

} // namespace JText
