/**
 * @file tour_chapters.hh
 * @brief The tour's chapters on the pretend screen (spec 031 T022, T027,
 *        T030, T036): what each step says, what completes it, which
 *        demonstration it plays and which pretend screen it starts from.
 *        Pure data: no window, no settings.
 *
 * Captions are phrase keys (spec 024) and never name a shortcut: they say
 * `{key:hotkeys.capture}`, filled with the learner's own binding when shown
 * (FR-010). Spec 023's live script (tour_script.cc) stays until T041
 * removes the live tour.
 */

#pragma once

#include "tour_model.hh"

#include <vector>

namespace Tour
{

/// Every chapter of the pretend tour, in order.
std::vector<Chapter> pretendScript();

} // namespace Tour
