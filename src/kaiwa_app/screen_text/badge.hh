/// @file badge.hh
/// @brief The small label in the corner of the screen being read, while Auto
/// Text Tracking is on (spec 067 FR-013, T052).
///
/// The learner can always see that the screen is being read. It says the
/// name and nothing else, takes no clicks, hides while the session is locked,
/// and is one of KaiwaLens's own windows, so it is never read itself.
#pragma once

#include <string>

namespace Kaiwa::ScreenText::Badge
{

/// Once per loop on the main thread: shows, moves or hides the badge to match
/// the mode.
void update();

/// Once per loop: draws it when it changed.
void frame();

/// Whether the badge is on screen now (FR-013).
bool shown();

/// What it says while shown: the mode's name, or that the pointer's screen
/// is not shared (Wayland, contracts/interface.md).
std::string shownText();

/// At exit, before GLFW goes.
void shutdown();

} // namespace Kaiwa::ScreenText::Badge
