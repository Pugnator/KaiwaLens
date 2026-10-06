/**
 * @file popup_draw.hh
 * @brief Drawing the popups over recognised text, whoever recognised it
 *        (spec 031 T014, contracts/drawing-seams.md).
 *
 * The capture's popups (ocr_popups.cc) keep their global set, the pin, the
 * hover debounce and the lookups; the tour's pretend popups keep their own.
 * Both draw each popup's face here, so the pretend ones are the real ones.
 * Pure drawing: nothing here looks a word up or changes a mode.
 */

#pragma once

#include "imgui.h"
#include "jtext/jtext_widget.hh"
#include "popup_host_window.hh"
#include "popup_interaction.hh"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace KaiwaUI::Popups
{

/// One recognised line, as the overlay hands it over.
struct Model
{
    PopupHost::Rect box;   ///< Screen pixels, the recognised box plus its padding.
    bool vertical = false; ///< From the engine (OCRTextResult::vertical).
    std::string text;      ///< The raw recognised line, for the whole-line lookup and the log.
    std::vector<PopupInteraction::Word> words;
    std::vector<std::string> spanSurfaces; ///< Construction surface by span index.
};

/// The words of @p model as the text widget draws them: the words that are
/// words in five cycled hues, the rest in ink.
std::vector<JText::Token> tokensOf(const Model &model);

/// A popup's layout, kept between frames per ImGui context (the host's and
/// the test host's fonts differ), since the font does not change under it.
struct LayoutCache
{
    std::optional<JText::Layout> layout;
    ImGuiContext *context = nullptr;
};

/// What the pointer did to one popup this frame.
struct Seen
{
    int32_t hovered = -1; ///< token index
    int32_t clicked = -1; ///< token index
    /// A click on the popup's own ground, outside every word.
    bool background = false;
};

enum class Host
{
    /// An ImGui window of the current context at @p pos (the overlay's host).
    Window,
    /// A child region of the current window at screen @p pos (the tour's canvas).
    Child,
};

/// One popup's face: ground, frame and words at @p opacity, laid out to fit
/// @p size. @p index names it in the log (`Popup[i]: ...`, spec 025). @p front keeps a window above the card (the test
/// host, where both are windows of one context).
Seen drawOne(const std::string &id, int32_t index, const Model &model, const std::vector<JText::Token> &tokens,
             ImVec2 pos, ImVec2 size, float opacity, Host host, bool front, LayoutCache &cache);

/// What a set of popups tells its owner.
struct Sink
{
    /// The pointer arrived at a word.
    std::function<void(const PopupInteraction::Word &)> pointed;
    std::function<void(const PopupInteraction::Word &)> clicked;
};

/// A set's state between frames, owned by whoever owns the set.
struct SetState
{
    std::vector<LayoutCache> layouts;
    /// The word the pointer is on: "popup:token", so arriving is told from resting.
    std::string hovered;
};

/// @p models as child regions of the current window, each box offset by
/// @p origin (screen pixels), at @p opacity.
void drawSet(const std::vector<Model> &models, ImVec2 origin, float opacity, const Sink &sink, SetState &state);

} // namespace KaiwaUI::Popups
