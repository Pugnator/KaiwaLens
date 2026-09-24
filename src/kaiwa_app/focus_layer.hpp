/**
 * @file focus_layer.hpp
 * @brief What the focus tour draws (spec 023): the dimming, the hole in
 *        it, and the caption. It decides nothing - every rectangle comes
 *        from tour_layout, every word from the step script.
 *
 * Two native windows, both created the way the OCR popups are - topmost,
 * tool, non-activating - so the tour can never take focus from a video
 * (FR-004):
 *
 *   - the dim: one monitor, a uniform translucent black, with a hole cut
 *     out of its window REGION where the lit element is. Outside the region
 *     is not part of the window, so input there reaches the lit element;
 *     inside it, the dim swallows input (FR-002, research R2).
 *   - the caption: opaque, above the dim, painted with GDI in the theme's
 *     colours at the monitor's scaling (FR-020), with its buttons.
 *
 * Two windows rather than one because a layered window's alpha applies to
 * all of it: one window would have drawn a translucent caption.
 */

#pragma once

#include "tour_layout.hpp"

#include <optional>
#include <string>

namespace FocusLayer
{

struct CaptionView
{
    std::wstring title;
    std::wstring body;
    /// "Step 2 of 6"
    std::wstring position;
    /// Empty when the step waits for a real action: then there is no Next.
    std::wstring nextLabel;
    std::wstring skipLabel;
    std::wstring leaveLabel;
};

enum class Action
{
    None,
    Next,
    Skip,
    Leave,
};

/// The caption's pixel size for @p view at @p width, on the monitor at
/// @p monitorDpi (96 = 100%).
Tour::Size measureCaption(const CaptionView &view, int width, unsigned monitorDpi);

/**
 * @brief Show a step.
 *
 * @param monitor The monitor to dim.
 * @param hole    Where the lit element is; nothing lit when empty.
 * @param dim     False shows the caption alone - when KaiwaLens's own
 *                capture view is already the focus (research R7), or when
 *                the lit element is not on screen yet and dimming would
 *                leave the learner nothing to interact with.
 */
void show(const Tour::Rect &monitor, const std::optional<Tour::Rect> &hole, const Tour::Rect &caption,
          const CaptionView &view, unsigned monitorDpi, bool dim);

void hide();

/// Keep both windows above everything, including a capture view that was
/// raised after them. Cheap; never activates.
void raise();

/// What the learner pressed on the caption since the last call.
Action takeAction();

/// Word the caption window's title again, after a language switch. Its
/// text follows by itself: the tour builds it afresh every tick.
void refreshText();

/// Destroy both windows. At exit.
void shutdown();

} // namespace FocusLayer
