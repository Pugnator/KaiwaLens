/**
 * @file kanji_stroke_widget.hpp
 * @brief ImGui widget drawing a kanji from its KanjiVG strokes (#194).
 *
 * The core half (nihongo/kanji_strokes.hpp) turns KanjiVG's SVG paths into
 * polylines and is unit-tested without a window; this is only the drawing —
 * scale, colour by stroke order, number the pen-down points.
 */

#pragma once

#include <cstdint>

namespace KaiwaUI
{

/**
 * @brief Draw one kanji's strokes at the current cursor position.
 *
 * Looks the strokes up through the shared DictSearch (cached per codepoint —
 * the parse is cheap but the render loop calls this every frame). Draws
 * nothing and reserves no space when the codepoint is not in KanjiVG, so the
 * caller does not need to know which of KANJIDIC and KanjiVG covers more.
 *
 * @param codepoint Unicode codepoint of the kanji.
 * @param size Edge of the square canvas, in pixels.
 * @param showOrder Colour strokes by writing order and number each pen-down.
 * @return true when something was drawn (space was consumed).
 */
bool drawKanjiStrokes(uint32_t codepoint, float size, bool showOrder = true);

} // namespace KaiwaUI
