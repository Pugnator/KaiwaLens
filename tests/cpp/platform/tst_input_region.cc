/**
 * @file tst_input_region.cc
 * @brief The part of a popup window that takes clicks (spec 026 T054):
 * the rule behind every Overlay::setInputRegion, on both systems.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/input_region.hpp"

using namespace Kaiwa::Platform;

TEST(InputRegion, TheFirstRegionIsAlwaysSent)
{
    InputRegion region;
    // Even an empty one: the window must be told it passes everything.
    EXPECT_TRUE(region.set({}));
    EXPECT_TRUE(region.passesEverything());
}

TEST(InputRegion, AnUnchangedRegionIsNotSentAgain)
{
    InputRegion region;
    const std::vector<Rect> popups = {{10, 20, 100, 40}, {10, 70, 80, 40}};
    EXPECT_TRUE(region.set(popups));
    EXPECT_FALSE(region.set(popups)) << "every frame sends the same popups";
    EXPECT_TRUE(region.set({{10, 20, 100, 40}}));
    EXPECT_TRUE(region.set({}));
    EXPECT_FALSE(region.set({}));
}

TEST(InputRegion, EmptyRectanglesTakeNoClicksAndChangeNothing)
{
    InputRegion region;
    EXPECT_TRUE(region.set({{10, 20, 100, 40}}));
    // A popup still being laid out, zero-sized: the region is the same.
    EXPECT_FALSE(region.set({{10, 20, 100, 40}, {0, 0, 0, 30}, {5, 5, -3, 10}}));
    EXPECT_EQ(region.rects().size(), 1u);
    // Only empty ones: nothing takes clicks.
    EXPECT_TRUE(region.set({{0, 0, 0, 0}}));
    EXPECT_TRUE(region.passesEverything());
}

TEST(InputRegion, OverlapsAreTheirUnion)
{
    InputRegion region;
    region.set({{0, 0, 50, 50}, {25, 25, 50, 50}});
    EXPECT_TRUE(region.contains(10, 10));
    EXPECT_TRUE(region.contains(60, 60));
    EXPECT_TRUE(region.contains(30, 30));
    EXPECT_FALSE(region.contains(60, 10)); // between them: passes through
    EXPECT_FALSE(region.contains(75, 75)); // right and bottom edges are outside
}

TEST(InputRegion, XRectanglesFitSixteenBits)
{
    InputRegion region;
    region.set({{10, 20, 100, 40}, {-40000, 50000, 70000, 30}});
    const auto shorts = region.toShortRects();
    ASSERT_EQ(shorts.size(), 2u);
    EXPECT_EQ(shorts[0], (ShortRect{10, 20, 100, 40}));
    EXPECT_EQ(shorts[1].x, -32768);
    EXPECT_EQ(shorts[1].y, 32767);
    EXPECT_EQ(shorts[1].width, 65535);
    EXPECT_EQ(shorts[1].height, 30);
}
