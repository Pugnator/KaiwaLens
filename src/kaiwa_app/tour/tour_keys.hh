/**
 * @file tour_keys.hh
 * @brief The learner's shortcut as a key chord the tour's window can see
 *        pressed (spec 031 T010, research R6). Pure: no window.
 *
 * The tour never registers a shortcut (FR-002). When the tour window has
 * the keyboard, the learner's capture binding arrives as ordinary keys, and
 * the tour asks ImGui whether this chord was pressed. When the system
 * delivers it globally instead, hotkeys.cc hands it to the tour (FR-011).
 */

#pragma once

#include "imgui.h"

#include <string_view>

namespace Tour
{

/// The chord for a binding as the settings write it ("Ctrl+Alt+X"); 0 when
/// it names no key ImGui knows. @p macSwap: ImGui's macOS behaviour, where
/// Command reports as Ctrl and Control as Super; the binding's Win is
/// Command and its Ctrl is Control (FR-014 of spec 028).
ImGuiKeyChord chordOf(std::string_view binding, bool macSwap);

} // namespace Tour
