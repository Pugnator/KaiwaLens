/**
 * @file tst_kanji_strokes.cc
 * @brief SVG path flattening for KanjiVG strokes (issue #194).
 *
 * No dictionary required — pure parsing and geometry. The realistic inputs
 * are strokes of 食 and 、 copied verbatim from the imported corpus, so these
 * double as a record of what the data actually contains.
 */

#include <gtest/gtest.h>

#include "nihongo/kanji_strokes.hh"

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

// ── Stroke numbers ───────────────────────────────────────────────────────

/// 大 as KanjiVG lays it out, straightened: the horizontal from near the
/// left edge, the left sweep from the top through the crossing, the right
/// sweep from the crossing down to the right.
std::vector<Nihongo::KanjiStroke> dai()
{
    return buildKanjiStrokes(
        {"M14.5,41.5C35,41.5,70,40,95,39.5", "M53.5,12C53,45,40,80,14.5,98", "M54.5,47C63,65,78,85,95,97"}, {}, 8);
}

float distanceToStrokes(const StrokePoint &p, const std::vector<Nihongo::KanjiStroke> &strokes)
{
    float best = 1e9f;
    for (const auto &s : strokes)
    {
        for (std::size_t i = 0; i + 1 < s.points.size(); ++i)
        {
            const StrokePoint a = s.points[i];
            const StrokePoint b = s.points[i + 1];
            const float abx = b.x - a.x;
            const float aby = b.y - a.y;
            const float lenSq = abx * abx + aby * aby;
            float t = lenSq <= 0.0f ? 0.0f : ((p.x - a.x) * abx + (p.y - a.y) * aby) / lenSq;
            t = std::fmax(0.0f, std::fmin(1.0f, t));
            best = std::fmin(best, std::hypot(p.x - (a.x + abx * t), p.y - (a.y + aby * t)));
        }
    }
    return best;
}

TEST(StrokeNumbers, EveryLabelIsOnTheCanvasClearOfTheInkAndApart)
{
    const auto strokes = dai();
    ASSERT_EQ(strokes.size(), 3u);
    constexpr float kRadius = 5.0f;
    const auto labels = Nihongo::placeStrokeNumbers(strokes, kRadius);
    ASSERT_EQ(labels.size(), 3u);
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        const StrokePoint c = labels[i];
        EXPECT_GE(c.x, kRadius) << "label " << i + 1 << " off the left edge (the reported 1)";
        EXPECT_GE(c.y, kRadius);
        EXPECT_LE(c.x, kKanjiVgViewBox - kRadius);
        EXPECT_LE(c.y, kKanjiVgViewBox - kRadius);
        EXPECT_GE(distanceToStrokes(c, strokes), kRadius + 1.5f) << "label " << i + 1 << " on the ink";
        // Beside its own start, not somewhere else on the canvas.
        const StrokePoint p0 = strokes[i].points.front();
        EXPECT_LE(std::hypot(c.x - p0.x, c.y - p0.y), 3.0f * (kRadius + 2.5f)) << "label " << i + 1;
        for (std::size_t j = 0; j < i; ++j)
        {
            EXPECT_GE(std::hypot(c.x - labels[j].x, c.y - labels[j].y), 2.0f * kRadius) << i + 1 << " on " << j + 1;
        }
    }
}

TEST(StrokeNumbers, ALabelSitsBehindWhereThePenSetsOff)
{
    // A lone horizontal stroke in the middle: its number goes to the left
    // of the start, not on the way the pen travels (to the right).
    const auto strokes = buildKanjiStrokes({"M30,55C50,55,70,55,90,55"}, {}, 8);
    const auto labels = Nihongo::placeStrokeNumbers(strokes, 5.0f);
    ASSERT_EQ(labels.size(), 1u);
    EXPECT_LT(labels[0].x, 30.0f);

    // A lone vertical stroke: above its start.
    const auto down = buildKanjiStrokes({"M55,30C55,50,55,70,55,90"}, {}, 8);
    const auto above = Nihongo::placeStrokeNumbers(down, 5.0f);
    ASSERT_EQ(above.size(), 1u);
    EXPECT_LT(above[0].y, 30.0f);
}

TEST(StrokeNumbers, NoStrokesNoLabels)
{
    EXPECT_TRUE(Nihongo::placeStrokeNumbers({}, 5.0f).empty());
}
// Spec 032 T039: stroke playback cuts the drawing by arc length.
std::vector<Nihongo::KanjiStroke> twoStrokes()
{
    // An L: down 30, then right 10 (length 40); and a short dash.
    Nihongo::KanjiStroke el;
    el.type = "L";
    el.points = {{10.0f, 10.0f}, {10.0f, 40.0f}, {20.0f, 40.0f}};
    Nihongo::KanjiStroke dash;
    dash.type = "D";
    dash.points = {{50.0f, 50.0f}, {60.0f, 50.0f}};
    return {el, dash};
}

TEST(KanjiStrokes, PartialStrokeAtZeroIsNothing)
{
    EXPECT_TRUE(Nihongo::partialStrokes(twoStrokes(), 0.0).empty());
    EXPECT_TRUE(Nihongo::partialStrokes({}, 1.0).empty());
}

TEST(KanjiStrokes, PartialStrokeKeepsWholeStrokes)
{
    const auto one = Nihongo::partialStrokes(twoStrokes(), 1.0);
    ASSERT_EQ(one.size(), 1u);
    EXPECT_EQ(one[0].points.size(), 3u);
    EXPECT_EQ(Nihongo::partialStrokes(twoStrokes(), 2.0).size(), 2u);
}

TEST(KanjiStrokes, PartialStrokeCutsByArcLength)
{
    // Half the L is 20 of its 40: 20 down the first segment, not a point
    // halfway between its ends.
    const auto half = Nihongo::partialStrokes(twoStrokes(), 0.5);
    ASSERT_EQ(half.size(), 1u);
    ASSERT_EQ(half[0].points.size(), 2u);
    EXPECT_FLOAT_EQ(half[0].points[1].x, 10.0f);
    EXPECT_FLOAT_EQ(half[0].points[1].y, 30.0f);
    EXPECT_EQ(half[0].type, "L");
    // 35 of 40: past the corner, 5 along the second segment.
    const auto most = Nihongo::partialStrokes(twoStrokes(), 0.875);
    ASSERT_EQ(most[0].points.size(), 3u);
    EXPECT_FLOAT_EQ(most[0].points[2].x, 15.0f);
    EXPECT_FLOAT_EQ(most[0].points[2].y, 40.0f);
}

TEST(KanjiStrokes, PartialStrokePastTheEndIsTheWholeDrawing)
{
    const auto all = Nihongo::partialStrokes(twoStrokes(), 9.0);
    ASSERT_EQ(all.size(), 2u);
    EXPECT_EQ(all[1].points.size(), 2u);
}
} // anonymous namespace
