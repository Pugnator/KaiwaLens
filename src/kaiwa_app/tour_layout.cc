/**
 * @file tour_layout.cc
 * @brief Where the focus tour's hole and caption go (spec 023). See the header.
 */

#include "tour_layout.hpp"

#include <algorithm>
#include <array>

namespace Tour
{

namespace
{
int clampInt(int value, int low, int high)
{
    return high < low ? low : std::clamp(value, low, high);
}

Rect at(int x, int y, Size size)
{
    return Rect{x, y, x + size.w, y + size.h};
}
} // namespace

Rect unite(const Rect &a, const Rect &b)
{
    if (a.empty())
    {
        return b;
    }
    if (b.empty())
    {
        return a;
    }
    return Rect{std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right),
                std::max(a.bottom, b.bottom)};
}

Rect holeFor(const Rect &lit, const Rect &monitor, int padding)
{
    if (lit.empty() || monitor.empty())
    {
        return {};
    }
    Rect grown{lit.left - padding, lit.top - padding, lit.right + padding, lit.bottom + padding};
    Rect kept{std::max(grown.left, monitor.left), std::max(grown.top, monitor.top),
              std::min(grown.right, monitor.right), std::min(grown.bottom, monitor.bottom)};
    return kept.empty() ? Rect{} : kept;
}

Rect placeCaption(const std::optional<Rect> &hole, const Rect &workArea, Size caption, int gap)
{
    // A caption bigger than the screen is shrunk to it first; nothing below
    // can place what cannot fit anywhere.
    caption.w = std::clamp(caption.w, 1, std::max(1, workArea.width()));
    caption.h = std::clamp(caption.h, 1, std::max(1, workArea.height()));

    const int maxX = workArea.right - caption.w;
    const int maxY = workArea.bottom - caption.h;

    if (!hole || hole->empty())
    {
        const int x = workArea.left + (workArea.width() - caption.w) / 2;
        const int y = workArea.top + (workArea.height() * 2) / 3 - caption.h / 2;
        return at(clampInt(x, workArea.left, maxX), clampInt(y, workArea.top, maxY), caption);
    }

    const Rect &h = *hole;
    const int centreX = clampInt(h.left + h.width() / 2 - caption.w / 2, workArea.left, maxX);
    const int centreY = clampInt(h.top + h.height() / 2 - caption.h / 2, workArea.top, maxY);

    const std::array<Rect, 4> tries = {
        at(centreX, h.bottom + gap, caption),           // below
        at(h.right + gap, centreY, caption),            // right
        at(h.left - gap - caption.w, centreY, caption), // left
        at(centreX, h.top - gap - caption.h, caption),  // above
    };
    for (const Rect &candidate : tries)
    {
        if (workArea.contains(candidate) && !candidate.intersects(h))
        {
            return candidate;
        }
    }

    // Nothing fits whole: the largest free band beside the hole, with the
    // caption narrowed to it. A band excludes the hole by construction, so
    // whatever lands in it cannot overlap - which is the one promise here.
    const std::array<Rect, 4> bands = {
        Rect{workArea.left, h.bottom + gap, workArea.right, workArea.bottom},
        Rect{h.right + gap, workArea.top, workArea.right, workArea.bottom},
        Rect{workArea.left, workArea.top, h.left - gap, workArea.bottom},
        Rect{workArea.left, workArea.top, workArea.right, h.top - gap},
    };
    const Rect *best = nullptr;
    long long bestArea = 0;
    for (const Rect &band : bands)
    {
        if (band.empty())
        {
            continue;
        }
        const long long area = static_cast<long long>(band.width()) * band.height();
        if (area > bestArea)
        {
            best = &band;
            bestArea = area;
        }
    }
    if (best == nullptr)
    {
        return at(workArea.left, workArea.top, caption); // the hole is the whole screen
    }
    const Size fitted{std::min(caption.w, best->width()), std::min(caption.h, best->height())};
    return at(best->left + (best->width() - fitted.w) / 2, best->top + (best->height() - fitted.h) / 2, fitted);
}

bool trayRectPlausible(const Rect &rect, const std::optional<Rect> &notifyArea)
{
    constexpr int kSmallest = 12;
    constexpr int kLargest = 64;
    if (rect.empty() || rect.width() < kSmallest || rect.height() < kSmallest || rect.width() > kLargest ||
        rect.height() > kLargest)
    {
        return false;
    }
    return !notifyArea || notifyArea->empty() || notifyArea->contains(rect);
}

} // namespace Tour
