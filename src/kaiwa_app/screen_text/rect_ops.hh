/// @file rect_ops.hh
/// @brief The few rectangle operations the screen text cache shares
/// (spec 067). Desktop units, as capture.hh's Rect.
#pragma once

#include "kaiwa/platform/capture.hh"
#include "kaiwa/platform/screen_stream.hh"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Kaiwa::ScreenText
{

using Platform::Rect;
using Platform::ScreenStream::Point;

inline int32_t right(const Rect &r)
{
    return r.x + r.width;
}

inline int32_t bottom(const Rect &r)
{
    return r.y + r.height;
}

inline bool intersects(const Rect &a, const Rect &b)
{
    return !a.empty() && !b.empty() && a.x < right(b) && b.x < right(a) && a.y < bottom(b) && b.y < bottom(a);
}

/// Whether @p inner lies wholly inside @p outer.
inline bool contains(const Rect &outer, const Rect &inner)
{
    return inner.x >= outer.x && inner.y >= outer.y && right(inner) <= right(outer) && bottom(inner) <= bottom(outer);
}

inline bool contains(const Rect &r, Point p)
{
    return p.x >= r.x && p.x < right(r) && p.y >= r.y && p.y < bottom(r);
}

inline Rect unite(const Rect &a, const Rect &b)
{
    if (a.empty())
    {
        return b;
    }
    if (b.empty())
    {
        return a;
    }
    const int32_t x = std::min(a.x, b.x);
    const int32_t y = std::min(a.y, b.y);
    return Rect{x, y, std::max(right(a), right(b)) - x, std::max(bottom(a), bottom(b)) - y};
}

inline Rect grow(const Rect &r, int32_t by)
{
    return Rect{r.x - by, r.y - by, r.width + 2 * by, r.height + 2 * by};
}

/// The part of @p r inside @p area; empty when none.
inline Rect clip(const Rect &r, const Rect &area)
{
    const int32_t x = std::max(r.x, area.x);
    const int32_t y = std::max(r.y, area.y);
    const int32_t w = std::min(right(r), right(area)) - x;
    const int32_t h = std::min(bottom(r), bottom(area)) - y;
    return (w > 0 && h > 0) ? Rect{x, y, w, h} : Rect{};
}

/// Distance from @p p to @p r: 0 inside.
inline double distance(Point p, const Rect &r)
{
    const double dx = std::max({static_cast<double>(r.x - p.x), 0.0, static_cast<double>(p.x - (right(r) - 1))});
    const double dy = std::max({static_cast<double>(r.y - p.y), 0.0, static_cast<double>(p.y - (bottom(r) - 1))});
    return std::sqrt(dx * dx + dy * dy);
}

/// The larger of the gaps between two rectangles along the two axes: 0 when
/// they touch or overlap.
inline int32_t gap(const Rect &a, const Rect &b)
{
    const int32_t dx = std::max({a.x - right(b), b.x - right(a), 0});
    const int32_t dy = std::max({a.y - bottom(b), b.y - bottom(a), 0});
    return std::max(dx, dy);
}

} // namespace Kaiwa::ScreenText
