/**
 * @file tst_capture_mapping.cc
 * @brief Where a selection lies in a monitor's captured image (spec 026
 * T068, research R4): the proportional rule, on every system.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/capture_mapping.hh"

using namespace Kaiwa::Platform;

TEST(CaptureMapping, AnUnscaledMonitorMapsOneToOne)
{
    const Rect monitor{0, 0, 1920, 1080};
    EXPECT_EQ(mapAreaToImage({100, 200, 300, 400}, monitor, 1920, 1080), (Rect{100, 200, 300, 400}));
    EXPECT_FLOAT_EQ(imageScale(monitor, 1920), 1.0f);
}

TEST(CaptureMapping, ASecondMonitorIsOffsetByItsOrigin)
{
    const Rect monitor{1920, 0, 1920, 1080};
    EXPECT_EQ(mapAreaToImage({2000, 100, 50, 60}, monitor, 1920, 1080), (Rect{80, 100, 50, 60}));
}

TEST(CaptureMapping, AScaledMonitorRoundsOutward)
{
    // Logical 1920x1080 shared as 3840x2160: everything doubles.
    EXPECT_EQ(mapAreaToImage({10, 10, 100, 100}, {0, 0, 1920, 1080}, 3840, 2160), (Rect{20, 20, 200, 200}));
    EXPECT_FLOAT_EQ(imageScale({0, 0, 1920, 1080}, 3840), 2.0f);
    // 1.5x: 5..8 logical is 7.5..12 physical, so 7..12 - the whole selection.
    EXPECT_EQ(mapAreaToImage({5, 5, 3, 3}, {0, 0, 1280, 720}, 1920, 1080), (Rect{7, 7, 5, 5}));
}

TEST(CaptureMapping, ASelectionOutsideTheMonitorIsEmpty)
{
    const Rect monitor{0, 0, 1920, 1080};
    EXPECT_TRUE(mapAreaToImage({2000, 100, 50, 50}, monitor, 1920, 1080).empty());
    EXPECT_TRUE(mapAreaToImage({100, 100, 0, 50}, monitor, 1920, 1080).empty());
    EXPECT_TRUE(mapAreaToImage({100, 100, 50, 50}, monitor, 0, 1080).empty());
}

TEST(CaptureMapping, TheOverhangIsCutToTheMonitor)
{
    const Rect monitor{0, 0, 1920, 1080};
    EXPECT_EQ(mapAreaToImage({-50, -50, 200, 200}, monitor, 1920, 1080), (Rect{0, 0, 150, 150}));
    EXPECT_EQ(mapAreaToImage({1900, 1000, 200, 200}, monitor, 1920, 1080), (Rect{1900, 1000, 20, 80}));
}

TEST(CaptureMapping, ImageToAreaInvertsAreaToImage)
{
    const Rect monitor{1920, 0, 1920, 1080};
    const Rect area{2000, 100, 300, 200};
    const Rect pixels = mapAreaToImage(area, monitor, 3840, 2160);
    EXPECT_EQ(pixels, (Rect{160, 200, 600, 400}));
    EXPECT_EQ(mapImageToArea(pixels, monitor, 3840, 2160), area);
}
