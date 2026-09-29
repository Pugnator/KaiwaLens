/// @file capture_mapping.cc
/// @brief The proportional monitor-to-image mapping (capture_mapping.hh).

#include "kaiwa/platform/capture_mapping.hh"

#include <algorithm>
#include <cmath>

namespace Kaiwa::Platform
{

Rect mapAreaToImage(const Rect &area, const Rect &monitor, int imageWidth, int imageHeight)
{
    if (area.empty() || monitor.empty() || imageWidth <= 0 || imageHeight <= 0)
    {
        return {};
    }
    const int left = std::max(area.x, monitor.x);
    const int top = std::max(area.y, monitor.y);
    const int right = std::min(area.x + area.width, monitor.x + monitor.width);
    const int bottom = std::min(area.y + area.height, monitor.y + monitor.height);
    if (right <= left || bottom <= top)
    {
        return {};
    }
    const double sx = static_cast<double>(imageWidth) / monitor.width;
    const double sy = static_cast<double>(imageHeight) / monitor.height;
    const int x0 = static_cast<int>(std::floor((left - monitor.x) * sx));
    const int y0 = static_cast<int>(std::floor((top - monitor.y) * sy));
    const int x1 = std::min(imageWidth, static_cast<int>(std::ceil((right - monitor.x) * sx)));
    const int y1 = std::min(imageHeight, static_cast<int>(std::ceil((bottom - monitor.y) * sy)));
    if (x1 <= x0 || y1 <= y0)
    {
        return {};
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

Rect mapImageToArea(const Rect &pixels, const Rect &monitor, int imageWidth, int imageHeight)
{
    if (pixels.empty() || monitor.empty() || imageWidth <= 0 || imageHeight <= 0)
    {
        return {};
    }
    const double sx = static_cast<double>(monitor.width) / imageWidth;
    const double sy = static_cast<double>(monitor.height) / imageHeight;
    const int x0 = monitor.x + static_cast<int>(std::floor(pixels.x * sx));
    const int y0 = monitor.y + static_cast<int>(std::floor(pixels.y * sy));
    const int x1 = monitor.x + static_cast<int>(std::ceil((pixels.x + pixels.width) * sx));
    const int y1 = monitor.y + static_cast<int>(std::ceil((pixels.y + pixels.height) * sy));
    return {x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0)};
}

float imageScale(const Rect &monitor, int imageWidth)
{
    if (monitor.width <= 0 || imageWidth <= 0)
    {
        return 1.0f;
    }
    return static_cast<float>(imageWidth) / static_cast<float>(monitor.width);
}

} // namespace Kaiwa::Platform
