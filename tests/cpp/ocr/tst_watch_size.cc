/**
 * @file tst_watch_size.cc
 * @brief The reading size of a subtitle does not pulse when the same subtitle
 * is read again with a glyph different.
 */

#include <gtest/gtest.h>

#include "watch_stability.hh"

using namespace KaiwaUI::Watch;

namespace
{
Observation seen(const char *text, float size)
{
    Observation o;
    o.text = text;
    o.glyphSize = size;
    return o;
}

/// Shown at once, as Watch does with stabilize_text on.
StabilityPolicy policy()
{
    StabilityPolicy p;
    p.confirmations = 2;
    p.holdSeconds = 0.12;
    p.showFirstAtOnce = true;
    return p;
}
} // namespace

TEST(WatchSize, TwoReadingsOfTheSameLineWithOneGlyphDifferentAreTheSameLine)
{
    EXPECT_TRUE(sameLine("あいうえおかきくけこ", "あいうえおかきくけご"));
    EXPECT_TRUE(sameLine("同じ", "同じ"));
    EXPECT_FALSE(sameLine("あいうえおかきくけこ", "ぜんぜんちがうぶん"));
    EXPECT_FALSE(sameLine("あいう", ""));
}

TEST(WatchSize, AMisreadVariantOfTheShownLineKeepsTheSizeAlreadyShown)
{
    Stability s;
    const auto p = policy();
    EXPECT_TRUE(s.observe(seen("あいうえおかきくけこ", 40.0f), 0.0, p)); // shown at first sight
    // The next reading drops a glyph and measures a different size.
    EXPECT_FALSE(s.observe(seen("あいうえおかきくけご", 52.0f), 0.1, p));
    EXPECT_TRUE(s.observe(seen("あいうえおかきくけご", 52.0f), 0.3, p));
    EXPECT_EQ(s.current().text, "あいうえおかきくけご");
    EXPECT_FLOAT_EQ(s.current().glyphSize, 40.0f);
}

TEST(WatchSize, AWidthWobbleDoesNotMoveThePosition)
{
    auto withBox = [](float x, float y, float w, float h)
    {
        Observation o = seen("あいうえお", 40.0f);
        KaiwaUI::Strip::SourceLine line;
        line.beginCp = 0;
        line.endCp = 5;
        line.box.x = x;
        line.box.y = y;
        line.box.w = w;
        line.box.h = h;
        o.sourceLines.push_back(line);
        return o;
    };
    Stability s;
    auto p = policy();
    p.smoothing = 0.75f;
    p.deadband = 4.0f;
    s.observe(withBox(100, 200, 300, 40), 0.0, p);
    // The width reads 9 px wider; x and y read the same: they must stay put.
    s.observe(withBox(100, 200, 309, 40), 0.4, p);
    const auto &box = s.current().sourceLines[0].box;
    EXPECT_FLOAT_EQ(box.x, 100.0f);
    EXPECT_FLOAT_EQ(box.y, 200.0f);
}

TEST(WatchSize, ANewLineTakesItsOwnSize)
{
    Stability s;
    const auto p = policy();
    EXPECT_TRUE(s.observe(seen("あいうえおかきくけこ", 40.0f), 0.0, p));
    EXPECT_FALSE(s.observe(seen("ぜんぜんちがうぶんです", 64.0f), 0.1, p));
    EXPECT_TRUE(s.observe(seen("ぜんぜんちがうぶんです", 64.0f), 0.3, p));
    EXPECT_FLOAT_EQ(s.current().glyphSize, 64.0f);
}
