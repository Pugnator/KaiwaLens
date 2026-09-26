/**
 * @file vertical_orientation.hpp
 * @brief Unicode's vertical orientation of a code point (UTR #50; spec 025,
 *        research R12).
 *
 * Which way a character stands in a column: kanji and kana upright, Latin
 * and the dashes turned a quarter turn, and the brackets, punctuation, small
 * kana and marks like ー "transformed" - drawn as the font's vertical glyph
 * where it has one, else upright (Tu) or turned (Tr). This is the property
 * a browser's `text-orientation: mixed` follows; the data is generated from
 * the Unicode file (tools/gen_vertical_orientation.py).
 */
#pragma once

#include <cstdint>

namespace JText
{

enum class VerticalOrientation
{
    Upright,            ///< U
    Rotated,            ///< R
    TransformedUpright, ///< Tu: the font's vertical glyph, else upright
    TransformedRotated  ///< Tr: the font's vertical glyph, else turned
};

VerticalOrientation verticalOrientation(uint32_t codepoint);

} // namespace JText
