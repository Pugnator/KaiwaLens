/// @file capture_mapping.cc
/// @brief The proportional monitor-to-image mapping (capture_mapping.hh).

#include "kaiwa/platform/capture_mapping.hh"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Kaiwa::Platform
{

Rect mapAreaToImage(const Rect &area, const Rect &monitor, int32_t imageWidth, int32_t imageHeight)
{
    if (area.empty() || monitor.empty() || imageWidth <= 0 || imageHeight <= 0)
    {
        return {};
    }
    const int32_t left = std::max(area.x, monitor.x);
    const int32_t top = std::max(area.y, monitor.y);
    const int32_t right = std::min(area.x + area.width, monitor.x + monitor.width);
    const int32_t bottom = std::min(area.y + area.height, monitor.y + monitor.height);
    if (right <= left || bottom <= top)
    {
        return {};
    }
    const double sx = static_cast<double>(imageWidth) / monitor.width;
    const double sy = static_cast<double>(imageHeight) / monitor.height;
    const int32_t x0 = static_cast<int32_t>(std::floor((left - monitor.x) * sx));
    const int32_t y0 = static_cast<int32_t>(std::floor((top - monitor.y) * sy));
    const int32_t x1 = std::min(imageWidth, static_cast<int32_t>(std::ceil((right - monitor.x) * sx)));
    const int32_t y1 = std::min(imageHeight, static_cast<int32_t>(std::ceil((bottom - monitor.y) * sy)));
    if (x1 <= x0 || y1 <= y0)
    {
        return {};
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

Rect mapImageToArea(const Rect &pixels, const Rect &monitor, int32_t imageWidth, int32_t imageHeight)
{
    if (pixels.empty() || monitor.empty() || imageWidth <= 0 || imageHeight <= 0)
    {
        return {};
    }
    const double sx = static_cast<double>(monitor.width) / imageWidth;
    const double sy = static_cast<double>(monitor.height) / imageHeight;
    const int32_t x0 = monitor.x + static_cast<int32_t>(std::floor(pixels.x * sx));
    const int32_t y0 = monitor.y + static_cast<int32_t>(std::floor(pixels.y * sy));
    const int32_t x1 = monitor.x + static_cast<int32_t>(std::ceil((pixels.x + pixels.width) * sx));
    const int32_t y1 = monitor.y + static_cast<int32_t>(std::ceil((pixels.y + pixels.height) * sy));
    return {x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0)};
}

float imageScale(const Rect &monitor, int32_t imageWidth)
{
    if (monitor.width <= 0 || imageWidth <= 0)
    {
        return 1.0f;
    }
    return static_cast<float>(imageWidth) / static_cast<float>(monitor.width);
}

Rect toLogical(const Rect &area, const Rect &layout, float factor)
{
    if (factor <= 0.0f)
    {
        return area;
    }
    const double f = static_cast<double>(factor);
    const int32_t x0 = layout.x + static_cast<int32_t>(std::floor(area.x / f));
    const int32_t y0 = layout.y + static_cast<int32_t>(std::floor(area.y / f));
    const int32_t x1 = layout.x + static_cast<int32_t>(std::ceil((area.x + area.width) / f));
    const int32_t y1 = layout.y + static_cast<int32_t>(std::ceil((area.y + area.height) / f));
    return {x0, y0, x1 - x0, y1 - y0};
}

Rect fromLogical(const Rect &area, const Rect &layout, float factor)
{
    if (factor <= 0.0f)
    {
        return area;
    }
    const double f = static_cast<double>(factor);
    const int32_t x0 = static_cast<int32_t>(std::floor((area.x - layout.x) * f));
    const int32_t y0 = static_cast<int32_t>(std::floor((area.y - layout.y) * f));
    const int32_t x1 = static_cast<int32_t>(std::ceil((area.x + area.width - layout.x) * f));
    const int32_t y1 = static_cast<int32_t>(std::ceil((area.y + area.height - layout.y) * f));
    return {x0, y0, x1 - x0, y1 - y0};
}

Rect boundingBox(const std::vector<Rect> &rects)
{
    Rect box;
    bool any = false;
    int32_t right = 0;
    int32_t bottom = 0;
    for (const Rect &rect : rects)
    {
        if (rect.empty())
        {
            continue;
        }
        if (!any)
        {
            box = rect;
            right = rect.x + rect.width;
            bottom = rect.y + rect.height;
            any = true;
            continue;
        }
        box.x = std::min(box.x, rect.x);
        box.y = std::min(box.y, rect.y);
        right = std::max(right, rect.x + rect.width);
        bottom = std::max(bottom, rect.y + rect.height);
    }
    if (any)
    {
        box.width = right - box.x;
        box.height = bottom - box.y;
    }
    return box;
}

void resampleRegion(const Image &image, Image &out, const Rect &region)
{
    if (image.empty() || out.width <= 0 || out.height <= 0 || out.pixels.empty())
    {
        return;
    }
    const int32_t x0Out = std::max(region.x, 0);
    const int32_t y0Out = std::max(region.y, 0);
    const int32_t x1Out = std::min(region.x + region.width, out.width);
    const int32_t y1Out = std::min(region.y + region.height, out.height);
    const double sx = static_cast<double>(image.width) / out.width;
    const double sy = static_cast<double>(image.height) / out.height;
    const auto at = [&image](int32_t x, int32_t y, int32_t c)
    {
        return static_cast<double>(image.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride) +
                                                static_cast<std::size_t>(x) * 4 + static_cast<std::size_t>(c)]);
    };
    for (int32_t y = y0Out; y < y1Out; ++y)
    {
        // Pixel centres, clamped to the source.
        const double fy = std::clamp((y + 0.5) * sy - 0.5, 0.0, static_cast<double>(image.height - 1));
        const int32_t y0 = static_cast<int32_t>(fy);
        const int32_t y1 = std::min(y0 + 1, image.height - 1);
        const double wy = fy - y0;
        for (int32_t x = x0Out; x < x1Out; ++x)
        {
            const double fx = std::clamp((x + 0.5) * sx - 0.5, 0.0, static_cast<double>(image.width - 1));
            const int32_t x0 = static_cast<int32_t>(fx);
            const int32_t x1 = std::min(x0 + 1, image.width - 1);
            const double wx = fx - x0;
            for (int32_t c = 0; c < 4; ++c)
            {
                const double top = at(x0, y0, c) * (1.0 - wx) + at(x1, y0, c) * wx;
                const double bottom = at(x0, y1, c) * (1.0 - wx) + at(x1, y1, c) * wx;
                out.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(out.stride) +
                           static_cast<std::size_t>(x) * 4 + static_cast<std::size_t>(c)] =
                    static_cast<std::uint8_t>(std::lround(top * (1.0 - wy) + bottom * wy));
            }
        }
    }
}

Image resampled(const Image &image, int32_t width, int32_t height)
{
    if (image.empty() || width <= 0 || height <= 0 || (width == image.width && height == image.height))
    {
        return image;
    }
    Image out;
    out.width = width;
    out.height = height;
    out.stride = width * 4;
    out.originX = image.originX;
    out.originY = image.originY;
    out.pixels.resize(static_cast<std::size_t>(out.stride) * static_cast<std::size_t>(height));
    resampleRegion(image, out, Rect{0, 0, width, height});
    return out;
}

} // namespace Kaiwa::Platform
