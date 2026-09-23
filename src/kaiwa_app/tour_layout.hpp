/**
 * @file tour_layout.hpp
 * @brief Where the focus tour's hole and caption go (spec 023). Pure: no
 *        window. Every rectangle the layer draws was computed here.
 *
 * All coordinates are screen pixels. The process is per-monitor DPI aware
 * (GLFW declares it at glfwInit, research R3), so these are physical pixels
 * on every monitor and nothing here scales anything.
 */

#pragma once

#include <optional>

namespace Tour
{

/// Half-open: `right` and `bottom` are one past the last pixel, as Win32's
/// RECT is, so two rectangles that share an edge do not intersect.
struct Rect
{
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int width() const
    {
        return right - left;
    }
    int height() const
    {
        return bottom - top;
    }
    bool empty() const
    {
        return right <= left || bottom <= top;
    }
    bool intersects(const Rect &other) const
    {
        return !empty() && !other.empty() && left < other.right && other.left < right && top < other.bottom &&
               other.top < bottom;
    }
    bool contains(const Rect &other) const
    {
        return !other.empty() && other.left >= left && other.top >= top && other.right <= right &&
               other.bottom <= bottom;
    }
    bool operator==(const Rect &) const = default;
};

struct Size
{
    int w = 0;
    int h = 0;
};

/// The smallest rectangle holding both. An empty one contributes nothing.
Rect unite(const Rect &a, const Rect &b);

/// The lit element grown by @p padding and kept on @p monitor. Empty when
/// the element is not on that monitor at all.
Rect holeFor(const Rect &lit, const Rect &monitor, int padding);

/**
 * @brief Where the caption goes (FR-001: never over the lit element).
 *
 * Tries, in order, below the hole, right of it, left of it, above it -
 * the first placement wholly inside @p workArea and clear of the hole wins.
 * When none fits, it takes the largest free band beside the hole and
 * narrows the caption to fit it, which still cannot touch the hole. With no
 * hole it sits centred in the lower third, where a caption over nothing in
 * particular reads as a caption rather than a dialog.
 *
 * The one case it cannot satisfy is a hole covering the whole work area;
 * it then returns the top-left corner and overlaps. No step produces that:
 * the full-screen capture view is shown caption-only (research R7).
 */
Rect placeCaption(const std::optional<Rect> &hole, const Rect &workArea, Size caption, int gap);

/**
 * @brief Whether a notification-area icon rectangle can be believed (R8).
 *
 * What Windows reports for an icon it has tucked into the hidden-icons area
 * is not reliably documented, so a rectangle is trusted only when it looks
 * like one visible icon: 12 to 64 pixels on each side [H] and inside the
 * notification area when that is known.
 */
bool trayRectPlausible(const Rect &rect, const std::optional<Rect> &notifyArea);

} // namespace Tour
