/**
 * @file tst_tour_layout.cc
 * @brief The focus tour's caption never covers what it is pointing at
 *        (spec 023, FR-001), wherever that is and however big the screen.
 *
 * The caption sits beside a hole the layer cuts over the lit element. If it
 * ever lands on the hole, the learner is told to use a thing the tour is
 * covering. The sweep below puts the hole everywhere on a monitor, at three
 * display scalings, and holds placement to its two promises: clear of the
 * hole, and on the screen.
 */

#include <gtest/gtest.h>

#include "tour_layout.hpp"

#include <format>

using namespace Tour;

namespace
{
/// A 1920x1080 monitor at @p scale, with a 48 px taskbar at the bottom.
Rect workAreaAt(double scale)
{
    const int w = static_cast<int>(1920 * scale);
    const int h = static_cast<int>(1080 * scale);
    return Rect{0, 0, w, h - static_cast<int>(48 * scale)};
}
} // namespace

// ──────────────────────────────────────────────────────────────────────
// The sweep: holes of three sizes at every point of a grid over the
// monitor, at 100%, 150% and 200%.
// ──────────────────────────────────────────────────────────────────────
TEST(TourLayout, CaptionNeverCoversTheHoleAndStaysOnScreen)
{
    for (const double scale : {1.0, 1.5, 2.0})
    {
        const Rect work = workAreaAt(scale);
        const Size caption{static_cast<int>(380 * scale), static_cast<int>(150 * scale)};
        const int gap = static_cast<int>(12 * scale);

        for (const Size hole : {Size{60, 30}, Size{600, 400}, Size{1700, 900}})
        {
            const Size h{static_cast<int>(hole.w * scale), static_cast<int>(hole.h * scale)};
            for (int x = work.left; x + h.w <= work.right; x += work.width() / 12)
            {
                for (int y = work.top; y + h.h <= work.bottom; y += work.height() / 12)
                {
                    const Rect lit{x, y, x + h.w, y + h.h};
                    const Rect placed = placeCaption(lit, work, caption, gap);
                    const auto where = std::format("scale {} hole {}x{} at {},{}", scale, h.w, h.h, lit.left, lit.top);
                    ASSERT_FALSE(placed.intersects(lit)) << where;
                    ASSERT_TRUE(work.contains(placed)) << where;
                }
            }
        }
    }
}

// ──────────────────────────────────────────────────────────────────────
// The preferred place is below: that is where a learner's eye goes after
// the thing it is pointing at.
// ──────────────────────────────────────────────────────────────────────
TEST(TourLayout, BelowIsPreferredWhenItFits)
{
    const Rect work{0, 0, 1920, 1032};
    const Rect lit{800, 200, 1100, 400};
    const Rect placed = placeCaption(lit, work, Size{380, 150}, 12);
    EXPECT_EQ(placed.top, lit.bottom + 12);
    EXPECT_GE(placed.left, work.left);
}

// ──────────────────────────────────────────────────────────────────────
// A hole touching the bottom edge sends the caption elsewhere, not off
// the screen.
// ──────────────────────────────────────────────────────────────────────
TEST(TourLayout, AHoleAtTheBottomEdgeSendsTheCaptionElsewhere)
{
    const Rect work{0, 0, 1920, 1032};
    const Rect lit{800, 900, 1100, 1032};
    const Rect placed = placeCaption(lit, work, Size{380, 150}, 12);
    EXPECT_FALSE(placed.intersects(lit));
    EXPECT_TRUE(work.contains(placed));
    EXPECT_LT(placed.top, lit.bottom);
}

// ──────────────────────────────────────────────────────────────────────
// No free band whole: the caption narrows rather than overlapping.
// ──────────────────────────────────────────────────────────────────────
TEST(TourLayout, TheCaptionNarrowsBeforeItOverlaps)
{
    const Rect work{0, 0, 1000, 800};
    const Rect lit{120, 120, 880, 680}; // leaves 108 px bands on every side
    const Rect placed = placeCaption(lit, work, Size{400, 160}, 12);
    EXPECT_FALSE(placed.intersects(lit));
    EXPECT_TRUE(work.contains(placed));
    EXPECT_LE(placed.height(), 108);
}

// ──────────────────────────────────────────────────────────────────────
// No hole: centred low, for a caption about nothing in particular.
// ──────────────────────────────────────────────────────────────────────
TEST(TourLayout, WithoutAHoleTheCaptionSitsCentredLow)
{
    const Rect work{0, 0, 1920, 1032};
    const Rect placed = placeCaption(std::nullopt, work, Size{380, 150}, 12);
    EXPECT_EQ(placed.left, (1920 - 380) / 2);
    EXPECT_GT(placed.top, 1032 / 2);
    EXPECT_TRUE(work.contains(placed));
}

// ──────────────────────────────────────────────────────────────────────
// The hole: padded, and never off the monitor.
// ──────────────────────────────────────────────────────────────────────
TEST(TourLayout, TheHoleIsPaddedAndKeptOnTheMonitor)
{
    const Rect monitor{0, 0, 1920, 1080};
    EXPECT_EQ(holeFor(Rect{100, 100, 200, 150}, monitor, 8), (Rect{92, 92, 208, 158}));
    EXPECT_EQ(holeFor(Rect{0, 0, 50, 50}, monitor, 8), (Rect{0, 0, 58, 58})) << "clamped at the corner";
    EXPECT_TRUE(holeFor(Rect{3000, 0, 3100, 50}, monitor, 8).empty()) << "on another monitor";
    EXPECT_TRUE(holeFor(Rect{}, monitor, 8).empty());
}

// ──────────────────────────────────────────────────────────────────────
// A notification-area rectangle is believed only when it looks like one
// visible icon (research R8).
// ──────────────────────────────────────────────────────────────────────
TEST(TourLayout, ATrayRectangleMustLookLikeOneVisibleIcon)
{
    const Rect notifyArea{1500, 1032, 1920, 1080};
    EXPECT_TRUE(trayRectPlausible(Rect{1700, 1040, 1724, 1064}, notifyArea));
    EXPECT_FALSE(trayRectPlausible(Rect{}, notifyArea)) << "nothing reported";
    EXPECT_FALSE(trayRectPlausible(Rect{0, 0, 1920, 48}, notifyArea)) << "the whole taskbar is not an icon";
    EXPECT_FALSE(trayRectPlausible(Rect{100, 100, 124, 124}, notifyArea)) << "an icon-sized rect elsewhere";
    EXPECT_TRUE(trayRectPlausible(Rect{100, 100, 124, 124}, std::nullopt)) << "size alone when the area is unknown";
}

TEST(TourLayout, UnitingIgnoresEmptyRectangles)
{
    EXPECT_EQ(unite(Rect{}, Rect{1, 2, 3, 4}), (Rect{1, 2, 3, 4}));
    EXPECT_EQ(unite(Rect{0, 0, 10, 10}, Rect{5, 5, 20, 30}), (Rect{0, 0, 20, 30}));
}
