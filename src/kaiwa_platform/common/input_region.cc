/// @file input_region.cc
/// @brief The click-taking region's rule (spec 026 T054). See the header.

#include "kaiwa/platform/input_region.hh"

#include <cstdint>
#include <algorithm>
#include <limits>

namespace Kaiwa::Platform
{

namespace
{
std::int16_t clampShort(int64_t v)
{
    return static_cast<std::int16_t>(
        std::clamp<int64_t>(v, std::numeric_limits<std::int16_t>::min(), std::numeric_limits<std::int16_t>::max()));
}

std::uint16_t clampUnsigned(int64_t v)
{
    return static_cast<std::uint16_t>(std::clamp<int64_t>(v, 0, std::numeric_limits<std::uint16_t>::max()));
}
} // namespace

bool InputRegion::set(const std::vector<Rect> &rects)
{
    std::vector<Rect> kept;
    kept.reserve(rects.size());
    for (const Rect &r : rects)
    {
        if (!r.empty())
        {
            kept.push_back(r);
        }
    }
    if (known_ && kept == rects_)
    {
        return false;
    }
    rects_ = std::move(kept);
    known_ = true;
    return true;
}

std::vector<ShortRect> InputRegion::toShortRects() const
{
    std::vector<ShortRect> out;
    out.reserve(rects_.size());
    for (const Rect &r : rects_)
    {
        out.push_back({clampShort(r.x), clampShort(r.y), clampUnsigned(r.width), clampUnsigned(r.height)});
    }
    return out;
}

bool InputRegion::contains(int32_t x, int32_t y) const
{
    return std::any_of(rects_.begin(), rects_.end(),
                       [&](const Rect &r) { return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height; });
}

} // namespace Kaiwa::Platform
