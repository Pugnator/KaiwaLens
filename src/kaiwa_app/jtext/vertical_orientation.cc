/**
 * @file vertical_orientation.cc
 * @brief The UTR #50 lookup over the generated ranges (spec 025, R12).
 */

#include "vertical_orientation.hpp"

#include <algorithm>
#include <iterator>

namespace JText
{
namespace
{

struct Range
{
    uint32_t first;
    uint32_t last;
    VerticalOrientation orientation;
};

constexpr Range kRanges[] = {
#include "vertical_orientation_data.inc"
};

} // namespace

VerticalOrientation verticalOrientation(uint32_t codepoint)
{
    const auto it = std::upper_bound(std::begin(kRanges), std::end(kRanges), codepoint,
                                     [](uint32_t c, const Range &range) { return c < range.first; });
    if (it == std::begin(kRanges))
    {
        return VerticalOrientation::Rotated;
    }
    const Range &range = *(it - 1);
    return codepoint <= range.last ? range.orientation : VerticalOrientation::Rotated;
}

} // namespace JText
