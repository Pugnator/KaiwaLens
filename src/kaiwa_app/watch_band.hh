/// @file watch_band.hh
/// @brief What Watch reads, for the screen text cache to leave to it
/// (spec 067 FR-021): the band, and the lines it last accepted there.
///
/// Watch keeps its own band; Auto Text Tracking does not read it, and a word
/// looked up inside it answers from these lines. Main thread only, as Watch's
/// state is.
#pragma once

#include "kaiwa/platform/capture.hh"

#include <optional>
#include <string>
#include <vector>

namespace KaiwaUI::Watch
{

/// One line Watch accepted, in desktop units.
struct BandLine
{
    Kaiwa::Platform::Rect box;
    std::string text;
    bool vertical = false;
};

struct BandReading
{
    Kaiwa::Platform::Rect band;  ///< the area Watch reads, in desktop units
    std::vector<BandLine> lines; ///< what it shows now; empty between subtitles
};

/// Watch's band and lines while it runs; nullopt while it does not.
std::optional<BandReading> bandReading();

} // namespace KaiwaUI::Watch
