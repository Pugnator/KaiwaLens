/// @file watch_cadence.hh
/// @brief How soon Watch looks at its band again (owner's question about the
/// delay before a changed subtitle's readings appear, 2026-10-20).
///
/// A subtitle that replaces another is shown only after a second look has
/// seen the same text (strip.stabilize_text). At a 400 ms interval that second
/// look used to wait a whole interval; measured over a video with clean
/// captions, asking for it a moment after the first look instead took the
/// median delay from 701 ms to 451 ms with text_hold_ms 120, and from 701 ms
/// to 601 ms with 300 (docs/screen_text_design_decisions.md 007).
#pragma once

#include <algorithm>

namespace KaiwaUI::Watch
{

/// The longest wait before the confirming look at a candidate text [H].
constexpr double kConfirmLookSeconds = 0.1;

/// Seconds after one look until the next. A full interval, except while a
/// different text waits for its confirming look: then no longer than
/// kConfirmLookSeconds. Looks happen only when the band changed, so waiting
/// texts are the only ones this makes more frequent.
inline double lookDelay(double intervalSeconds, bool confirming)
{
    return confirming ? std::min(intervalSeconds, kConfirmLookSeconds) : intervalSeconds;
}

} // namespace KaiwaUI::Watch
