/**
 * @file tst_kanji_strokes.cc
 * @brief SVG path flattening for KanjiVG strokes (issue #194).
 *
 * No dictionary required — pure parsing and geometry. The realistic inputs
 * are strokes of 食 and 、 copied verbatim from the imported corpus, so these
 * double as a record of what the data actually contains.
 */

#include <gtest/gtest.h>

#include "nihongo/kanji_strokes.hpp"

#include <cmath>
#include <string>
#include <vector>

namespace
{
using Nihongo::buildKanjiStrokes;
using Nihongo::flattenSvgPath;
using Nihongo::kKanjiVgViewBox;
using Nihongo::StrokePoint;

constexpr float kEps = 0.01f;

TEST(SvgPath, MoveAndOneAbsoluteCubic)
{
    // M then C: start point plus 8 flattened segments.
    const auto pts = flattenSvgPath("M10,10C20,10,30,20,30,30", 8);
    ASSERT_EQ(pts.size(), 9u);
    EXPECT_NEAR(pts.front().x, 10.0f, kEps);
    EXPECT_NEAR(pts.front().y, 10.0f, kEps);
    EXPECT_NEAR(pts.back().x, 30.0f, kEps);
    EXPECT_NEAR(pts.back().y, 30.0f, kEps);
}

TEST(SvgPath, RelativeCubicAccumulates)
{
    // c is relative to the current point; the endpoint must land at 30,30.
    const auto pts = flattenSvgPath("M10,10c10,0,20,10,20,20", 8);
    ASSERT_FALSE(pts.empty());
    EXPECT_NEAR(pts.back().x, 30.0f, kEps);
    EXPECT_NEAR(pts.back().y, 30.0f, kEps);
}

TEST(SvgPath, NegativeNumberWithoutSeparator)
{
    // "3.93-0.97" is two numbers. This is the detail that breaks naive
    // tokenisers, and KanjiVG uses it everywhere.
    const auto pts = flattenSvgPath("M52.75,10.5c0.11,0.98-0.19,2.67-0.97,3.93", 4);
    ASSERT_FALSE(pts.empty());
    EXPECT_NEAR(pts.back().x, 52.75f - 0.97f, kEps);
    EXPECT_NEAR(pts.back().y, 10.5f + 3.93f, kEps);
}

TEST(SvgPath, ImplicitCommandRepetition)
{
    // Numbers after a completed c continue it as another cubic — KanjiVG
    // writes long strokes as one command with several coordinate sets.
    const auto one = flattenSvgPath("M0,0c1,0,2,0,3,0", 4);
    const auto two = flattenSvgPath("M0,0c1,0,2,0,3,0c1,0,2,0,3,0", 4);
    const auto implicit = flattenSvgPath("M0,0c1,0,2,0,3,0,1,0,2,0,3,0", 4);
    ASSERT_FALSE(implicit.empty());
    EXPECT_EQ(implicit.size(), two.size());
    EXPECT_GT(implicit.size(), one.size());
    EXPECT_NEAR(implicit.back().x, 6.0f, kEps);
}

TEST(SvgPath, SmoothCubicReflectsThePreviousControl)
{
    // S after C: first control = reflection of the previous second control.
    // With C's c2 at (20,0) ending at (30,0), S's implied c1 is (40,0); a
    // symmetric S to (60,0) with c2 (50,0) keeps the curve on the x axis.
    const auto pts = flattenSvgPath("M0,0C10,0,20,0,30,0S50,0,60,0", 8);
    ASSERT_FALSE(pts.empty());
    EXPECT_NEAR(pts.back().x, 60.0f, kEps);
    for (const auto &p : pts)
    {
        EXPECT_NEAR(p.y, 0.0f, kEps);
    }
}

TEST(SvgPath, RealStrokeFromTheCorpus)
{
    // 食's first stroke, verbatim from KanjiVG_stroke (098df-s1).
    const auto pts = flattenSvgPath("M52.75,10.5c0.11,0.98-0.19,2.67-0.97,3.93C45,25.34,31.75,41.25,20.75,48.75", 16);
    ASSERT_GE(pts.size(), 33u); // 1 + two cubics * 16
    // The stroke sweeps down-left across the character; its extremes must
    // stay inside the 109x109 viewBox.
    for (const auto &p : pts)
    {
        EXPECT_GE(p.x, 0.0f);
        EXPECT_LE(p.x, kKanjiVgViewBox);
        EXPECT_GE(p.y, 0.0f);
        EXPECT_LE(p.y, kKanjiVgViewBox);
    }
    EXPECT_NEAR(pts.back().x, 20.75f, kEps);
    EXPECT_NEAR(pts.back().y, 48.75f, kEps);
}

TEST(SvgPath, RefusesWhatItCannotParse)
{
    EXPECT_TRUE(flattenSvgPath("").empty());
    EXPECT_TRUE(flattenSvgPath("M10,10L20,20").empty());                       // L: outside the alphabet
    EXPECT_TRUE(flattenSvgPath("M10,10C20,10,30").empty());                    // truncated cubic
    EXPECT_TRUE(flattenSvgPath("C10,0,20,0,30,0").empty());                    // curve before any moveto
    EXPECT_TRUE(flattenSvgPath("M10,10").empty());                             // bare moveto is not a stroke
    EXPECT_TRUE(flattenSvgPath("M10,10c1,0,2,0,3,0M5,5c1,0,2,0,3,0").empty()); // two pen-downs
}

TEST(KanjiStrokes, KeepsOrderAndSkipsTheMalformed)
{
    const std::vector<std::string> paths = {
        "M10,10c10,0,20,10,20,20", // fine
        "M10,10L20,20",            // refused
        "M50,50c5,0,10,5,10,10",   // fine
    };
    const std::vector<std::string> types = {"㇐", "?", "㇑"};
    const auto strokes = buildKanjiStrokes(paths, types, 8);
    ASSERT_EQ(strokes.size(), 2u);
    EXPECT_NEAR(strokes[0].points.front().x, 10.0f, kEps);
    EXPECT_EQ(strokes[0].type, "㇐");
    EXPECT_NEAR(strokes[1].points.front().x, 50.0f, kEps);
    EXPECT_EQ(strokes[1].type, "㇑");
}

TEST(KanjiStrokes, FirstPointIsThePenDown)
{
    // Stroke-order hints hang off the first point, so it must be the
    // moveto target, not a curve sample.
    const auto strokes = buildKanjiStrokes({"M52.75,10.5c0.11,0.98-0.19,2.67-0.97,3.93"}, {}, 8);
    ASSERT_EQ(strokes.size(), 1u);
    EXPECT_NEAR(strokes[0].points.front().x, 52.75f, kEps);
    EXPECT_NEAR(strokes[0].points.front().y, 10.5f, kEps);
}
} // anonymous namespace
