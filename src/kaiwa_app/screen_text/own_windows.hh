/// @file own_windows.hh
/// @brief Keeping KaiwaLens out of what the screen text cache reads (spec 067
/// T011, research R6).
///
/// The cache reads the whole monitor all the time, so a card, a toast, a
/// capture's word boxes or Watch's helpers would be read as text on the page.
/// Each visible window of KaiwaLens is a mask over the tiles under it: those
/// are never compared, so what the page held there stays what the cache
/// knows. A mask, not an exclusion from capture, so Watch's helpers stay in
/// the learner's own screen recordings (watch decision 008) and one rule
/// serves every system.
#pragma once

#include "kaiwa/platform/capture.hh"

#include <vector>

namespace Kaiwa::ScreenText::OwnWindows
{

/// The rectangles of KaiwaLens's visible windows, in desktop units. Main
/// thread only (GLFW).
std::vector<Kaiwa::Platform::Rect> visible();

/// Once per loop on the main thread: while the mode is on, hands the session
/// the rectangles when they changed. Does nothing while it is off.
void update();

} // namespace Kaiwa::ScreenText::OwnWindows
