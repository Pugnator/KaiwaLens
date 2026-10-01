/**
 * @file kanji_stroke_draw.hh
 * @brief Drawing a kanji from its strokes, whoever has them (spec 031 T013).
 *
 * The card's diagrams draw strokes the corpus holds (kanji_stroke_widget.hh
 * looks them up by codepoint); the tour's pretend card draws strokes its
 * mock set holds. Both draw here, so the pretend diagram is the real one.
 * Pure drawing: no lookup, nothing live.
 */

#pragma once

#include "imgui.h"
#include "nihongo/kanji_strokes.hh"

#include <vector>

namespace KaiwaUI
{

/// @p strokes in a square of edge @p size at the cursor, coloured by order
/// and numbered when @p showOrder. Reserves the square.
/// @return false, drawing nothing, when there are no strokes.
bool drawKanjiStrokes(const std::vector<Nihongo::KanjiStroke> &strokes, float size, bool showOrder = true);

/// @p strokes large, on the foreground over the small diagram at
/// @p cellMin, as large as fits between @p withinMin and @p withinMax (up to
/// 360 px), moved in to stay there.
void drawKanjiZoom(const std::vector<Nihongo::KanjiStroke> &strokes, ImVec2 cellMin, ImVec2 withinMin,
                   ImVec2 withinMax);

} // namespace KaiwaUI
