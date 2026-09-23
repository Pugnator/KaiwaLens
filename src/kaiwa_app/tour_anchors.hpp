/**
 * @file tour_anchors.hpp
 * @brief Where the things the focus tour points at are (spec 023, research R4).
 *
 * A step names what it lights - `card.pitch`, `ocr.popups` - and never how
 * that thing is drawn. The thing reports where it is, in screen pixels, in
 * one of two ways:
 *
 *   - Items inside the ImGui host report themselves while they are drawn,
 *     one call right after the item. An item not drawn this frame is gone:
 *     the card closed, the page changed.
 *   - Native windows are asked. They register a provider once, and the
 *     board calls it when a step wants to know - a popup that exists does
 *     not have to remember to say so every frame.
 *
 * Main thread only, like everything that draws.
 */

#pragma once

#include "tour_layout.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace TourAnchors
{

/// Start of a frame: what ImGui items reported last frame is forgotten.
void beginFrame();

/// @p name is at @p screen this frame.
void report(std::string_view name, const Tour::Rect &screen);

/// The ImGui item just drawn is @p name. Converts its rectangle from the
/// host window's client pixels to screen pixels (research R3).
void reportLastImGuiItem(std::string_view name);

/// The ImGui host window itself, frame and all, is @p name - for a screen
/// that fills the host, like the word card.
void reportHostWindow(std::string_view name);

using Provider = std::function<std::optional<Tour::Rect>()>;

/// A native window's way of saying where it is: asked on demand.
void provide(std::string name, Provider provider);

/// Where @p name is now, or nothing when it is not on screen.
std::optional<Tour::Rect> find(std::string_view name);

} // namespace TourAnchors
