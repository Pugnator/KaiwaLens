/**
 * @file tst_tile_grid.cc
 * @brief The change tracker of the screen text cache (spec 067, T006).
 *
 * Synthetic frames only: what a tile reports is what its pixels did.
 */

#include <gtest/gtest.h>

#include "screen_text/tile_grid.hh"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>

using namespace Kaiwa::ScreenText;
using Clock = TileGrid::Clock;

namespace
{

Kaiwa::Platform::Image blank(int32_t w, int32_t h, float scale = 1.0f)
{
    Kaiwa::Platform::Image image;
    image.width = w;
    image.height = h;
    image.stride = w * 4;
    image.scale = scale;
    image.pixels.assign(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(h), 0);
    return image;
}

/// Paints one pixel white.
void poke(Kaiwa::Platform::Image &image, int32_t x, int32_t y)
{
    const std::size_t at =
        static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride) + static_cast<std::size_t>(x) * 4;
    image.pixels[at] = 255;
}

bool has(const std::vector<int32_t> &v, int32_t i)
{
    return std::find(v.begin(), v.end(), i) != v.end();
}

} // namespace

TEST(TileGrid, FirstFrameMarksEveryTileChanged)
{
    TileGrid grid;
    const auto changed = grid.update(blank(128, 64), std::nullopt, Clock::now());
    EXPECT_EQ(grid.columns(), 4);
    EXPECT_EQ(grid.rows(), 2);
    EXPECT_EQ(changed.size(), 8u);
}

TEST(TileGrid, OnlyTilesInsideTheDamageAreCompared)
{
    TileGrid grid;
    auto frame = blank(128, 64);
    grid.update(frame, std::nullopt, Clock::now());

    // Two tiles change; the report names only the first.
    poke(frame, 5, 5);    // tile 0
    poke(frame, 100, 40); // tile 7
    const auto changed = grid.update(frame, std::vector<Kaiwa::Platform::Rect>{{0, 0, 32, 32}}, Clock::now());
    EXPECT_EQ(changed, std::vector<int32_t>{0});

    // A report that covers the other one finds it.
    const auto later = grid.update(frame, std::vector<Kaiwa::Platform::Rect>{{96, 32, 32, 32}}, Clock::now());
    EXPECT_EQ(later, std::vector<int32_t>{7});
}

TEST(TileGrid, NoReportComparesEverything)
{
    TileGrid grid;
    auto frame = blank(128, 64);
    grid.update(frame, std::nullopt, Clock::now());
    poke(frame, 100, 40);
    const auto changed = grid.update(frame, std::nullopt, Clock::now());
    EXPECT_EQ(changed, std::vector<int32_t>{7});
}

TEST(TileGrid, AnOverReportingSystemChangesNothingWhenPixelsAreEqual)
{
    TileGrid grid;
    const auto frame = blank(128, 64);
    grid.update(frame, std::nullopt, Clock::now());
    // GNOME reports the whole screen on every frame: the comparison says none.
    const auto changed = grid.update(frame, std::vector<Kaiwa::Platform::Rect>{{0, 0, 128, 64}}, Clock::now());
    EXPECT_TRUE(changed.empty());
}

TEST(TileGrid, AMaskedTileIsNeverComparedOrMarked)
{
    TileGrid grid;
    auto frame = blank(128, 64);
    grid.update(frame, std::nullopt, Clock::now());
    grid.setMasked({{0, 0, 32, 32}});
    EXPECT_TRUE(grid.masked(0));
    EXPECT_FALSE(grid.masked(1));

    poke(frame, 5, 5);
    poke(frame, 40, 5);
    const auto changed = grid.update(frame, std::nullopt, Clock::now());
    EXPECT_FALSE(has(changed, 0));
    EXPECT_TRUE(has(changed, 1));
    EXPECT_EQ(grid.history(0) & 1u, 0u); // no change recorded in the last frame
}

TEST(TileGrid, ATileUncoveredByOurWindowIsComparedThoughNoReportNamesIt)
{
    // A card over tile 0 closes; the frame that shows the page again came
    // while the tile was still masked, and the system will not report it twice.
    TileGrid grid;
    auto frame = blank(128, 64);
    grid.update(frame, std::nullopt, Clock::now());
    grid.setMasked({{0, 0, 32, 32}});
    poke(frame, 5, 5);
    EXPECT_FALSE(has(grid.update(frame, std::vector<Rect>{{0, 0, 32, 32}}, Clock::now()), 0));

    grid.setMasked({});
    const auto changed = grid.update(frame, std::vector<Rect>{}, Clock::now()); // nothing reported
    EXPECT_TRUE(has(changed, 0));
    EXPECT_FALSE(has(changed, 1));
    // Compared once: the next silent frame leaves it alone.
    EXPECT_FALSE(has(grid.update(frame, std::vector<Rect>{}, Clock::now()), 0));
}

TEST(TileGrid, AnUncoveredTileThatDidNotChangeIsNotReported)
{
    TileGrid grid;
    auto frame = blank(128, 64);
    grid.update(frame, std::nullopt, Clock::now());
    grid.setMasked({{0, 0, 32, 32}});
    grid.update(frame, std::vector<Rect>{}, Clock::now());
    grid.setMasked({});
    EXPECT_TRUE(grid.update(frame, std::vector<Rect>{}, Clock::now()).empty());
}

TEST(TileGrid, ASizeOrScaleChangeResetsAndMarksEveryTile)
{
    TileGrid grid;
    grid.update(blank(128, 64), std::nullopt, Clock::now());
    EXPECT_EQ(grid.update(blank(128, 64), std::nullopt, Clock::now()).size(), 0u);

    const auto resized = grid.update(blank(160, 64), std::nullopt, Clock::now());
    EXPECT_EQ(grid.columns(), 5);
    EXPECT_EQ(resized.size(), 10u);

    // The same pixels at another scale are another monitor: 160 px at 2x is
    // 80 desktop units, three tiles wide.
    const auto rescaled = grid.update(blank(160, 64, 2.0f), std::nullopt, Clock::now());
    EXPECT_EQ(grid.columns(), 3);
    EXPECT_EQ(rescaled.size(), static_cast<std::size_t>(grid.tileCount()));
}

TEST(TileGrid, HistoryHoldsOneBitPerFrameOverTheWindow)
{
    TileGrid grid;
    auto frame = blank(64, 32);
    grid.update(frame, std::nullopt, Clock::now()); // bit set by the reset
    poke(frame, 1, 1);
    grid.update(frame, std::nullopt, Clock::now()); // changed
    grid.update(frame, std::nullopt, Clock::now()); // still
    grid.update(frame, std::nullopt, Clock::now()); // still

    // Bit 0 is the newest frame: still, still, changed, reset.
    EXPECT_EQ(grid.history(0) & 0b1111u, 0b1100u);
    EXPECT_EQ(grid.changesInWindow(0), 2);
    EXPECT_TRUE(grid.changedAt(0).has_value());

    // A tile that never changed after the reset has only the reset bit.
    EXPECT_EQ(grid.changesInWindow(1), 1);
}

TEST(TileGrid, HistoryForgetsFramesOlderThanTheWindow)
{
    TileGrid grid;
    const auto frame = blank(32, 32);
    grid.update(frame, std::nullopt, Clock::now());
    for (int32_t i = 0; i < kHistoryFrames; ++i)
    {
        grid.update(frame, std::nullopt, Clock::now());
    }
    EXPECT_EQ(grid.changesInWindow(0), 0);
}

TEST(TileGrid, PaintedPixelsAreNotChanges)
{
    // Spec 068 R2: where the stream shows Lens Mode's window (X11, XWayland),
    // its marks appearing or going are not a change of the page.
    TileGrid grid;
    auto frame = blank(128, 64);
    grid.update(frame, std::nullopt, Clock::now());

    // A mark painted over tile 1 (x 32..63): reported as nothing, once the
    // grid knows where the lens paints.
    grid.setPainted({{36, 4, 20, 6}});
    for (int32_t x = 36; x < 56; ++x)
    {
        poke(frame, x, 6);
    }
    EXPECT_TRUE(grid.update(frame, std::nullopt, Clock::now()).empty());

    // The page under it changing outside the mark still counts.
    poke(frame, 40, 20);
    EXPECT_EQ(grid.update(frame, std::nullopt, Clock::now()), std::vector<int32_t>{1});

    // The lens going: its old marks stay ignored while the compositor catches up.
    grid.setPainted({});
    for (int32_t x = 36; x < 56; ++x)
    {
        const std::size_t at =
            static_cast<std::size_t>(6) * static_cast<std::size_t>(frame.stride) + static_cast<std::size_t>(x) * 4;
        frame.pixels[at] = 0;
    }
    EXPECT_TRUE(grid.update(frame, std::nullopt, Clock::now()).empty());
}
