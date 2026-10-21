/// @file lens.hh
/// @brief Lens Mode (spec 068): while Auto Text Tracking reads the screen and
/// the lens key is held, readings, word boundaries, familiarity and grammar
/// are drawn over the screen's own text, in a click-through window of their
/// own (contracts/lens-host.md). Main thread only, as the badge.
#pragma once

#include "screen_text/lens_layout.hh"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

struct GLFWwindow;

namespace Kaiwa::ScreenText::Lens
{

/// Once per loop, before drawing: annotates the lines read since the last
/// call (a few at a time, on the Local lane), and lays the lens out again
/// when the cache, the annotations, the layers or the hovered word changed.
void update();

/// Once per loop, after the main window: draws the lens if it changed.
void frame();

/// At exit, before GLFW goes.
void shutdown();

/// The lens's own window, nullptr before it is made: the cache leaves it out
/// of the windows it masks (own_windows.cc), since it covers the monitor.
GLFWwindow *window();

/// The learner's layers, as Settings keeps them (FR-014).
LayerChoice layers();

/// Settings changed a layer, the key or the hover rest: read them again now
/// (FR-016), not at the next periodic look.
void reloadSettings();

/// Where the word holding character @p cp of line @p lineId begins, as the
/// engine divided the line for the lens, when that line (with this @p text) has
/// been described: a lookup at the pointer then starts at the word the lens
/// marks, so the card and the lens name the same word (US3 scenario 2). Any
/// thread.
std::optional<std::size_t> wordStart(uint64_t lineId, const std::string &text, std::size_t cp);

} // namespace Kaiwa::ScreenText::Lens
