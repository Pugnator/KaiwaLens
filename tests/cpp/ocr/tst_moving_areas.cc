/**
 * @file tst_moving_areas.cc
 * @brief Finding a playing picture, and the text that holds still over it
 * (spec 067 US3, T035, research R5), on synthetic frames.
 */

#include <gtest/gtest.h>

#include "screen_text/moving_areas.hh"
#include "screen_text/tile_grid.hh"

#include <chrono>
#include <cstdint>
#include <vector>

using namespace Kaiwa::ScreenText;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace
{

constexpr int32_t kW = 640;
constexpr int32_t kH = 360;

/// A monitor with a picture at (64,64) size @p blockW x @p blockH whose
/// shade is @p shade, and a caption at (128,160) 128x32 whose shade is
/// @p caption (inside the picture when it is big enough).
Kaiwa::Platform::Image screen(int32_t blockW, int32_t blockH, uint8_t shade, uint8_t caption)
{
    Kaiwa::Platform::Image image;
    image.width = kW;
    image.height = kH;
    image.stride = kW * 4;
    image.scale = 1.0f;
    image.pixels.assign(static_cast<std::size_t>(image.stride) * kH, 0);
    auto paint = [&](int32_t x0, int32_t y0, int32_t w, int32_t h, uint8_t v)
    {
        for (int32_t y = y0; y < y0 + h; ++y)
        {
            for (int32_t x = x0; x < x0 + w; ++x)
            {
                image.pixels[static_cast<std::size_t>(y) * image.stride + static_cast<std::size_t>(x) * 4] = v;
            }
        }
    };
    paint(64, 64, blockW, blockH, shade);
    paint(128, 160, 128, 32, caption);
    return image;
}

struct Playback
{
    TileGrid grid;
    MovingAreas areas;
    Clock::time_point t0 = Clock::now();
    int32_t frame = 0;

    /// One frame at 100 ms spacing. @p shade moves the picture; @p caption
    /// is the caption's own shade.
    MovingAreas::Change step(int32_t blockW, int32_t blockH, uint8_t shade, uint8_t caption)
    {
        const auto now = t0 + std::chrono::milliseconds(100 * frame++);
        grid.update(screen(blockW, blockH, shade, caption), std::nullopt, now);
        return areas.update(grid, now);
    }
    Clock::time_point now() const
    {
        return t0 + std::chrono::milliseconds(100 * frame);
    }
};

} // namespace

TEST(MovingArea, ABlockChangingInMostFramesBecomesAMovingArea)
{
    Playback p;
    int32_t started = 0;
    for (int32_t i = 0; i < 14; ++i)
    {
        const auto c = p.step(320, 160, static_cast<uint8_t>(10 + i * 7), 200);
        started += static_cast<int32_t>(c.started.size());
    }
    EXPECT_EQ(started, 1);
    ASSERT_EQ(p.areas.areas().size(), 1u);
    const Rect b = p.areas.areas()[0].bounds;
    EXPECT_GE(b.width, kMovingMinWidth);
    EXPECT_GE(b.height, kMovingMinHeight);
    EXPECT_TRUE(contains(Rect{0, 0, kW, kH}, b));
}

TEST(MovingArea, NothingIsJudgedBeforeEnoughFramesHaveBeenSeen)
{
    Playback p;
    for (int32_t i = 0; i < kMovingMinFrames - 2; ++i)
    {
        EXPECT_TRUE(p.step(320, 160, static_cast<uint8_t>(10 + i * 7), 200).started.empty());
    }
}

TEST(MovingArea, ASmallChangingBlockIsNotAMovingArea)
{
    Playback p;
    for (int32_t i = 0; i < 14; ++i)
    {
        p.step(96, 64, static_cast<uint8_t>(10 + i * 7), 200);
    }
    EXPECT_TRUE(p.areas.areas().empty());
}

TEST(MovingArea, AStillCaptionInsideThePictureIsHandedOutOnceAsAnOverlay)
{
    Playback p;
    std::vector<Rect> overlays;
    for (int32_t i = 0; i < 20; ++i)
    {
        const auto c = p.step(320, 160, static_cast<uint8_t>(10 + i * 7), 200);
        overlays.insert(overlays.end(), c.overlays.begin(), c.overlays.end());
    }
    ASSERT_FALSE(overlays.empty());
    // The caption's tiles, and only once: no overlay is repeated while it holds still.
    const Rect caption{128, 160, 128, 32};
    bool anyOnCaption = false;
    for (const Rect &o : overlays)
    {
        anyOnCaption = anyOnCaption || intersects(o, caption);
    }
    EXPECT_TRUE(anyOnCaption);
    const std::size_t after = overlays.size();
    for (int32_t i = 20; i < 26; ++i)
    {
        const auto c = p.step(320, 160, static_cast<uint8_t>(10 + i * 7), 200);
        EXPECT_TRUE(c.overlays.empty());
    }
    EXPECT_EQ(overlays.size(), after);
}

TEST(MovingArea, ANewCaptionOfTheSameShapeIsHandedOutAgainOnceItHoldsStill)
{
    Playback p;
    for (int32_t i = 0; i < 20; ++i)
    {
        p.step(320, 160, static_cast<uint8_t>(10 + i * 7), 200);
    }
    // The subtitle changes to another text of the same size.
    std::vector<Rect> next;
    for (int32_t i = 20; i < 30; ++i)
    {
        const auto c = p.step(320, 160, static_cast<uint8_t>(10 + i * 7), 90);
        next.insert(next.end(), c.overlays.begin(), c.overlays.end());
    }
    EXPECT_FALSE(next.empty());
}

TEST(MovingArea, APausedPictureBecomesOrdinaryScreenAgainAfterTwoSeconds)
{
    Playback p;
    for (int32_t i = 0; i < 14; ++i)
    {
        p.step(320, 160, static_cast<uint8_t>(10 + i * 7), 200);
    }
    ASSERT_EQ(p.areas.areas().size(), 1u);
    const Rect bounds = p.areas.areas()[0].bounds;
    const int32_t tile = p.areas.areas()[0].tiles[0];
    EXPECT_TRUE(p.areas.moving(tile));

    // No frames come while it is paused: only the clock moves.
    EXPECT_TRUE(p.areas.update(p.grid, p.now() + 1s).stopped.empty());
    const auto c = p.areas.update(p.grid, p.now() + 2500ms);
    ASSERT_EQ(c.stopped.size(), 1u);
    EXPECT_EQ(c.stopped[0], bounds);
    EXPECT_FALSE(p.areas.moving(tile));
    EXPECT_TRUE(p.areas.areas().empty());
}

// A caption burned into a video: its own pixels hold still, the picture behind
// and around them moves. No tile of it is bit for bit unchanged.
TEST(MovingArea, ACaptionWithAMovingPictureBehindItIsStillFoundAsAnOverlay)
{
    TileGrid grid;
    MovingAreas areas;
    const auto t0 = Clock::now();
    std::vector<Rect> overlays;
    for (int32_t frame = 0; frame < 24; ++frame)
    {
        auto image = screen(320, 160, static_cast<uint8_t>(10 + frame * 9), 200);
        // The caption's tiles: every other column is the caption's own ink,
        // the columns between are the picture showing through, changing.
        for (int32_t y = 160; y < 192; ++y)
        {
            for (int32_t x = 128; x < 256; ++x)
            {
                image.pixels[static_cast<std::size_t>(y) * image.stride + static_cast<std::size_t>(x) * 4] =
                    (x % 2 == 0) ? 200 : static_cast<uint8_t>(10 + frame * 9);
            }
        }
        const auto now = t0 + std::chrono::milliseconds(100 * frame);
        grid.update(image, std::nullopt, now);
        const auto c = areas.update(grid, now);
        overlays.insert(overlays.end(), c.overlays.begin(), c.overlays.end());
    }
    ASSERT_FALSE(areas.areas().empty());
    bool onCaption = false;
    for (const Rect &o : overlays)
    {
        onCaption = onCaption || intersects(o, Rect{128, 160, 128, 32});
    }
    EXPECT_TRUE(onCaption);
}
