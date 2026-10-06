/**
 * @file kanji_stroke_widget.hh
 * @brief ImGui widget drawing a kanji from its KanjiVG strokes (#194).
 *
 * The core half (nihongo/kanji_strokes.hh) turns KanjiVG's SVG paths into
 * polylines and is unit-tested without a window; this is only the drawing —
 * scale, colour by stroke order, number the pen-down points.
 */

#pragma once

#include "imgui.h"
#include "nihongo/kanji_strokes.hh"

#include <cstdint>
#include <vector>

namespace KaiwaUI
{

/// The corpus's strokes for @p codepoint, cached; empty when it has none
/// (yet). The reference stays valid while the program runs.
const std::vector<Nihongo::KanjiStroke> &kanjiStrokesFor(uint32_t codepoint);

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
bool drawKanjiStrokes(uint32_t codepoint, float size, bool showOrder = true, double strokesDone = -1.0);

/**
 * @brief The same diagram, large, over the small one while it is hovered:
 *        call right after drawKanjiStrokes when ImGui::IsItemHovered().
 *
 * A small canvas holds a kanji of twenty strokes and more as lines and
 * numbers on top of each other; this one is as large as the window allows,
 * up to 360 px, with bigger numbers, on the foreground draw list and kept
 * inside the window.
 *
 * @param codepoint The kanji.
 * @param cellMin Top-left screen position of the small diagram.
 */
void drawKanjiZoom(uint32_t codepoint, ImVec2 cellMin);

/**
 * @brief The Cut quiz canvas (Jukugo D17): the kanji drawn large, every
 *        stroke clickable, the selected ones lit gold.
 *
 * The player's claim "THESE strokes are the radical" is made by clicking
 * strokes on the drawn character itself — seeing the kanji is free,
 * knowing where its radical ends is the skill being asked. Hover
 * brightens the nearest stroke; a click toggles it.
 *
 * @param codepoint The kanji being cut.
 * @param size Edge of the square canvas, in pixels.
 * @param selected In/out selection flags, resized to the stroke count.
 * @return The stroke count, 0 when the kanji has no stroke data (nothing
 *         drawn, no space consumed).
 */
int32_t drawKanjiStrokePicker(uint32_t codepoint, float size, std::vector<char> &selected);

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
