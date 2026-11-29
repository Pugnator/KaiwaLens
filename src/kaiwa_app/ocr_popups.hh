/**
 * @file ocr_popups.hh
 * @brief The popups over a capture, as JText widgets (spec 025 T024).
 *
 * One model per recognised box: where it is on the screen, which way its
 * text runs, its words (the tokenizer's, with the construction spans the
 * grammar found) and the raw line. The popups draw every model as an ImGui
 * window in the popup host (popup_host_window.hh), each a JText widget,
 * and keep what the RichEdit windows kept: the coloured words, the
 * underlined constructions, the pinned word, hover-to-card, click-to-pin,
 * Space stepping in reading order, the whole-line lookup on the border.
 *
 * The UI test host has no capture and cannot usefully open the host
 * window; it presents models the same way and draws them inside its own
 * window (headless), so every behaviour above is tested on the same code
 * (research R10). What the host window itself does - translucency,
 * click-through, coexisting with the card - is the live checklist.
 */
#pragma once

#include "popup_draw.hh"
#include "popup_host_window.hh"
#include "popup_interaction.hh"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace KaiwaUI::Popups
{

// Model and the drawing of one popup: popup_draw.hh (spec 031 T014).

/// Replace the popups with @p models and show the host over them. In
/// headless mode (the UI test host) the host window is not shown.
void present(std::vector<Model> models);

/// Remove every popup and hide the host.
void clear();

/// The word card for the word that starts @p fromPoint (the line's text from
/// the character under the pointer to its end), as hovering a word opens it:
/// the scan resolves verb chains whole. @p context is the line, for the
/// lookup history. Used by the screen text cache's held key (spec 067).
/// @p withoutFocus: the card opens without taking the keyboard from the
/// application under it, as one opened by resting the pointer must (spec 068
/// FR-021: it closes once the pointer leaves, unless the learner clicks in).
void lookupFromScreenText(std::string fromPoint, std::string context, bool withoutFocus = false);

bool any();

/// One frame: the host window's ImGui frame with every popup drawn, and
/// the hover/click decisions acted on. Called every loop iteration by the
/// application; does nothing without popups or in headless mode.
void frame();

/// The same popups drawn as ImGui windows of the CURRENT context, at their
/// boxes relative to the main viewport: the UI host's seam.
void drawInCurrentWindow();

/// Space and Shift+Space: the next or previous word, its card, its pin.
bool step(int32_t step);

/// What a hover or click would look up, for the card pool's prefetch
/// (constructions, then every word), in reading order, deduplicated,
/// capped at 160.
std::vector<std::string> prefetchLookups();

/// The UI host: no host window, draw in the current context instead.
void setHeadless(bool headless);

/// For tests: the pinned word, if any.
std::optional<PopupInteraction::WordPosition> pinned();

} // namespace KaiwaUI::Popups
