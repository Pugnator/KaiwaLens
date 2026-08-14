/**
 * @file kanji_stroke_widget.hpp
 * @brief ImGui widget drawing a kanji from its KanjiVG strokes (#194).
 *
 * The core half (nihongo/kanji_strokes.hpp) turns KanjiVG's SVG paths into
 * polylines and is unit-tested without a window; this is only the drawing —
 * scale, colour by stroke order, number the pen-down points.
 */

#pragma once

#include "imgui.h"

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

/**
 * @brief Magnifier loupe over a stroke cell: the area of the kanji under
 *        the mouse, magnified, in a small lens that follows the cursor.
 *
 * Replaces the whole-kanji zoom tooltip in the games — a 3× blow-up of a
 * 280px cell covered half the board, where the question the player is
 * actually asking is "what is THIS corner of the character". Drawn on the
 * foreground draw list so it rides above every window; call once per frame
 * while the cell is hovered. Draws nothing when the kanji has no strokes.
 *
 * @param codepoint The kanji whose strokes fill the cell.
 * @param cellMin Top-left screen position of the cell the mouse is over.
 * @param cellSize Edge of that (square) cell, in pixels.
 * @param lensSize Edge of the loupe, in pixels.
 * @param zoom Magnification around the cursor point.
 */
void drawKanjiLens(uint32_t codepoint, ImVec2 cellMin, float cellSize, float lensSize = 170.0f, float zoom = 2.6f);

} // namespace KaiwaUI
