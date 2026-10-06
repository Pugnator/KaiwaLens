/// @file input_region.hh
/// @brief The part of a window that takes clicks, as a value (spec 026
/// T054): the rule behind every Overlay::setInputRegion.
///
/// A popup host is called every frame with the popups' rectangles. What
/// reaches the system is the region with nothing that cannot take a click
/// in it, and it is sent only when it changed: a shape request per frame
/// would be sixty round trips a second for nothing.
#pragma once

#include "kaiwa/platform/capture.hh"

#include <cstdint>
#include <vector>

namespace Kaiwa::Platform
{

/// A rectangle as X11 stores one: 16-bit origin, 16-bit unsigned size.
struct ShortRect
{
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    bool operator==(const ShortRect &) const = default;
};

class InputRegion
{
  public:
    /// Take @p rects (window pixels) as the region; true when it differs
    /// from the last one, i.e. when the system must be told.
    bool set(const std::vector<Rect> &rects);

    /// The region: empty rectangles dropped, the rest kept in order.
    /// Overlaps are left as they are - a shape is their union anyway.
    const std::vector<Rect> &rects() const
    {
        return rects_;
    }

    /// Nothing takes clicks: the whole window passes them through.
    bool passesEverything() const
    {
        return rects_.empty();
    }

    /// The region as X rectangles, each clamped to what 16 bits can hold.
    std::vector<ShortRect> toShortRects() const;

    /// Whether (@p x, @p y) - window pixels - takes the click.
    bool contains(int32_t x, int32_t y) const;

  private:
    std::vector<Rect> rects_;
    bool known_ = false; ///< set() has run at least once
};

} // namespace Kaiwa::Platform
