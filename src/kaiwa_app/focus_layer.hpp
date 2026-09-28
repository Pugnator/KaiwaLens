/**
 * @file focus_layer.hpp
 * @brief What the focus tour draws (spec 023): the dimming, the hole in
 *        it, and the caption. It decides nothing - every rectangle comes
 *        from tour_layout, every word from the step script.
 *
 * Two windows of KaiwaLens's own, drawn with ImGui on every system (spec
 * 026 T079, research R9; until then they were native Windows windows
 * painted with GDI). Both are overlays - topmost, off the taskbar, never
 * activated - so the tour can never take focus from a video (FR-004):
 *
 *   - the dim: one monitor, a uniform translucent black with a hole where
 *     the lit element is. Clicks on the dim do nothing; clicks in the hole
 *     reach the lit element (FR-002, research R2).
 *   - the caption: opaque, above the dim, in the theme's colours at the
 *     monitor's scaling (FR-020), with its buttons.
 *
 * Two windows rather than one so the dim can be translucent and the caption
 * not, and so the dim is drawn again only when the hole moves.
 */

#pragma once

#include "tour_layout.hpp"

#include <optional>
#include <string>

namespace FocusLayer
{

/// The caption's words, UTF-8.
struct CaptionView
{
    std::string title;
    std::string body;
    /// "Step 2 of 6"
    std::string position;
    /// Empty when the step waits for a real action: then there is no Next.
    std::string nextLabel;
    std::string skipLabel;
    std::string leaveLabel;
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

/// Once per frame, after the main window's: the caption is drawn (its
/// buttons light under the pointer), the dim only when its hole moved.
void frame();

/// What the learner pressed on the caption since the last call.
Action takeAction();

/// Word the caption window's title again, after a language switch. Its
/// text follows by itself: the tour builds it afresh every tick.
void refreshText();

/// What is on screen, for the interface tests: the windows are not the
/// system's to describe any more, so a test asks here (spec 026 T079).
struct Snapshot
{
    bool captionShown = false;
    bool dimShown = false;
    /// Screen pixels.
    Tour::Rect caption;
    Tour::Rect dim;
    std::optional<Tour::Rect> hole;
    /// Either window holds the keyboard focus - which FR-004 forbids.
    bool tookFocus = false;
};
Snapshot snapshot();

/// Whether a click at screen pixel (@p x, @p y) lands on the dim, and so
/// does nothing, rather than reaching what is under it.
bool dimTakesClickAt(int x, int y);

/// Destroy both windows. At exit.
void shutdown();

} // namespace FocusLayer
