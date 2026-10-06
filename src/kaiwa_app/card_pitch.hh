/**
 * @file card_pitch.hh
 * @brief The word card's pitch accent: the contour over the reading, the
 *        dictionary diagram and its explanation (#341). Moved out of
 *        word_info_window.cc unchanged (spec 031 T012), so the tour's pretend
 *        card draws with the same code.
 *
 * Pure drawing: the pitch helpers of nihongo/pitch_accent.hh and the
 * interface text, nothing live.
 */

#pragma once

#include "nihongo/pitch_accent.hh"

#include <cstdint>
#include <string>
#include <vector>

namespace KaiwaUI::Card
{

/// The pitch pattern as a picture: one dot per mora on a high or low row,
/// and a hollow dot for the following particle.
void drawPitchDiagram(const std::vector<std::string> &morae, const std::vector<Nihongo::MoraPitch> &pitches,
                      bool particleHigh);

/// The hover explanation for the pitch line, with the diagram.
void drawPitchTooltip(const std::vector<std::string> &morae, const std::vector<Nihongo::MoraPitch> &pitches,
                      const std::vector<int32_t> &accents);

/// @p kana with the contour of the first of @p accents, its number and its
/// shape's name, and the explanation on hover - or, with @p explain, beside
/// the line without one (the tour's demonstration points with a pretend
/// pointer). Draws nothing when the contour cannot describe this reading.
/// @return whether the pointer is over it this frame.
bool drawPitchReading(const std::string &kana, const std::vector<int32_t> &accents, bool explain = false);

} // namespace KaiwaUI::Card
