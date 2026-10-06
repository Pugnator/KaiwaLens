/**
 * @file tst_geometry.cc
 * @brief The decision gate for spec 019: does hand-written contour geometry
 *        reproduce OpenCV's?
 *
 * Spec 019 wants OpenCV out of the tree — ~22 MB in the shipped binary and a
 * 78 MB tarball at build time, for about fifteen operations. It also says
 * plainly that `findContours` is the crux, that it should be implemented and
 * validated FIRST, and that if it does not reproduce the baseline the right
 * answer is to stop.
 *
 * This file is that validation, and it is in two halves.
 *
 * The first half asserts against shapes whose answers are known by hand. That
 * matters more than it looks: a differential test alone would pass if both
 * implementations were wrong the same way, and it would leave nobody able to
 * say what the right answer was.
 *
 * The second half is differential, against OpenCV, while OpenCV is still
 * here. The tolerance is stated in `geometry.hh` and was fixed before the
 * code was written — contour count exact, area within 1% or 1 px², bounding
 * box within 1 px, min-area-rect corners within 1.5 px after matching each to
 * its nearest partner.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "ocr/geometry.hh"

#include <opencv2/imgproc.hpp>
#if __has_include(<opencv2/geometry.hpp>)
// OpenCV 5 moved the contour functions out of imgproc into their own
// header (#330). Both are included so this file builds against 4 and 5,
// which is the same thing postprocess.cc does.
#include <opencv2/geometry.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Kaiwa::OCR::Geom;

namespace
{

/// A canvas the tests draw on, and hand to both implementations.
struct Canvas
{
    int32_t w = 0;
    int32_t h = 0;
    std::vector<uint8_t> px;

    Canvas(int32_t width, int32_t height)
        : w(width), h(height), px(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0)
    {
    }

    void fill(int32_t x0, int32_t y0, int32_t rw, int32_t rh, uint8_t v = 255)
    {
        for (int32_t y = y0; y < y0 + rh; ++y)
        {
            for (int32_t x = x0; x < x0 + rw; ++x)
            {
                if (x >= 0 && y >= 0 && x < w && y < h)
                {
                    px[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = v;
                }
            }
        }
    }

    BinaryImage view() const
    {
        return BinaryImage{px.data(), w, h, w};
    }

    cv::Mat mat() const
    {
        // OpenCV writes its labels into the image it is given, so it gets a
        // copy. That difference is deliberate and documented in geometry.hh.
        return cv::Mat(h, w, CV_8UC1, const_cast<uint8_t *>(px.data())).clone();
    }
};

/// xorshift, so a "random" image is the same image on every machine and a
/// failure can be reproduced from the seed alone.
uint32_t nextRand(uint32_t &s)
{
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

/// Blobs of the kind a thresholded probability map actually contains: many
/// components, most of them small, some touching, a few with holes.
Canvas textLikeCanvas(uint32_t seed, int32_t w = 160, int32_t h = 96)
{
    Canvas c(w, h);
    uint32_t s = seed ? seed : 1;
    const int32_t blobs = 8 + static_cast<int32_t>(nextRand(s) % 10);
    for (int32_t i = 0; i < blobs; ++i)
    {
        const int32_t bw = 3 + static_cast<int32_t>(nextRand(s) % 22);
        const int32_t bh = 3 + static_cast<int32_t>(nextRand(s) % 14);
        const int32_t x = static_cast<int32_t>(nextRand(s) % static_cast<uint32_t>(w - bw - 1));
        const int32_t y = static_cast<int32_t>(nextRand(s) % static_cast<uint32_t>(h - bh - 1));
        c.fill(x, y, bw, bh);
        // One in four gets a hole, which is what separates RETR_EXTERNAL
        // from RETR_LIST and is the easiest thing to get wrong.
        if (bw > 6 && bh > 6 && (nextRand(s) % 4) == 0)
        {
            c.fill(x + 2, y + 2, bw - 4, bh - 4, 0);
        }
    }
    return c;
}

double areaOf(const std::vector<cv::Point> &c)
{
    return std::abs(cv::contourArea(c));
}

/// Corners match when each has a partner within @p tol. Compared as SETS
/// because a rectangle is the same rectangle whichever corner is listed
/// first — the comparison that assumed an order was the first thing to
/// produce a false failure here.
bool cornersAgree(const Quad &mine, const cv::Point2f theirs[4], float tol)
{
    for (int32_t i = 0; i < 4; ++i)
    {
        float best = std::numeric_limits<float>::max();
        for (int32_t j = 0; j < 4; ++j)
        {
            const float dx = mine.corner[i].x - theirs[j].x;
            const float dy = mine.corner[i].y - theirs[j].y;
            best = std::min(best, std::sqrt(dx * dx + dy * dy));
        }
        if (best > tol)
        {
            return false;
        }
    }
    return true;
}

} // namespace

/* ── Half one: answers known by hand ──────────────────────────────── */

TEST(GeomContours, OneRectangleIsOneContour)
{
    Canvas c(40, 20);
    c.fill(5, 4, 20, 10);

    const auto contours = findContours(c.view(), Retrieval::External);
    ASSERT_EQ(contours.size(), 1u);

    const Rect box = boundingRect(contours[0]);
    EXPECT_EQ(box.x, 5);
    EXPECT_EQ(box.y, 4);
    EXPECT_EQ(box.width, 20) << "inclusive of both edges, like cv::boundingRect";
    EXPECT_EQ(box.height, 10);

    // Shoelace over the boundary PIXEL CENTRES, so a 20x10 block of pixels
    // encloses 19x9. That is OpenCV's convention too, and the differential
    // test below is what proves it rather than this comment.
    EXPECT_NEAR(std::abs(contourArea(contours[0])), 19.0 * 9.0, 0.5);
}

TEST(GeomContours, SeparateBlobsAreSeparateContours)
{
    Canvas c(60, 20);
    c.fill(2, 2, 10, 10);
    c.fill(30, 2, 10, 10);
    c.fill(48, 5, 4, 4);
    EXPECT_EQ(findContours(c.view(), Retrieval::External).size(), 3u);
}

TEST(GeomContours, AHoleIsABorderOnlyWhenAskedFor)
{
    Canvas c(40, 40);
    c.fill(5, 5, 24, 24);
    c.fill(12, 12, 10, 10, 0); // punch a hole

    EXPECT_EQ(findContours(c.view(), Retrieval::External).size(), 1u) << "the hole is not an outer border";
    EXPECT_EQ(findContours(c.view(), Retrieval::List).size(), 2u) << "outer and hole";
}

TEST(GeomContours, DegenerateInputIsClampedNotFatal)
{
    Canvas empty(20, 20);
    EXPECT_TRUE(findContours(empty.view(), Retrieval::List).empty());

    const BinaryImage none{nullptr, 0, 0, 0};
    EXPECT_TRUE(findContours(none, Retrieval::List).empty());

    Canvas dot(10, 10);
    dot.fill(4, 4, 1, 1);
    const auto c = findContours(dot.view(), Retrieval::External);
    ASSERT_EQ(c.size(), 1u) << "a single pixel is a region";
    EXPECT_EQ(boundingRect(c[0]).width, 1);
}

TEST(GeomArea, ShoelaceOnKnownPolygons)
{
    EXPECT_NEAR(contourArea({{0, 0}, {4, 0}, {4, 3}, {0, 3}}), 12.0, 1e-9);
    // Signed, like cv::contourArea: reversing the winding flips the sign.
    EXPECT_NEAR(contourArea({{0, 3}, {4, 3}, {4, 0}, {0, 0}}), -12.0, 1e-9);
    EXPECT_NEAR(contourArea({{0, 0}, {4, 0}, {0, 3}}), 6.0, 1e-9) << "a triangle is half the box";
    EXPECT_EQ(contourArea({{1, 1}, {2, 2}}), 0.0) << "fewer than three points has no area";
}

TEST(GeomHull, WrapsThePointsAndDropsTheInterior)
{
    // A square with a point in the middle and points along an edge. The
    // hull is the four corners; nothing collinear or interior survives.
    const std::vector<Point> pts = {{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}, {5, 0}, {3, 0}};
    const auto hull = convexHull(pts);
    EXPECT_EQ(hull.size(), 4u);
    for (const Point &corner : {Point{0, 0}, Point{10, 0}, Point{10, 10}, Point{0, 10}})
    {
        EXPECT_NE(std::find(hull.begin(), hull.end(), corner), hull.end())
            << "corner " << corner.x << "," << corner.y << " missing from the hull";
    }
}

TEST(GeomMinAreaRect, FindsTheTightRectangleNotTheUprightOne)
{
    // A 45-degree square. Its upright bounding box has twice the area of
    // the rectangle that actually encloses it, so this fails loudly if the
    // calipers are not turning.
    const std::vector<Point> diamond = {{50, 0}, {100, 50}, {50, 100}, {0, 50}};
    const Quad q = minAreaRect(diamond);

    double side = 0.0;
    for (int32_t i = 0; i < 4; ++i)
    {
        const int32_t j = (i + 1) % 4;
        side = std::max(side,
                        static_cast<double>(std::hypot(q.corner[i].x - q.corner[j].x, q.corner[i].y - q.corner[j].y)));
    }
    const double expected = std::sqrt(50.0 * 50.0 + 50.0 * 50.0);
    EXPECT_NEAR(side, expected, 1.0) << "the tight rectangle is the diamond's own edge length";
}

TEST(GeomMinAreaRect, DegenerateInputIsClampedNotFatal)
{
    EXPECT_NO_THROW((void)minAreaRect({}));
    const Quad one = minAreaRect({{7, 9}});
    EXPECT_FLOAT_EQ(one.corner[0].x, 7.0f);
    EXPECT_FLOAT_EQ(one.corner[2].y, 9.0f);
    EXPECT_NO_THROW((void)minAreaRect({{1, 1}, {5, 5}}));
}

/* ── Half two: the same answers as OpenCV ─────────────────────────── */

TEST(GeomVsOpenCV, ContourCountMatchesOnTextLikeImages)
{
    for (uint32_t seed = 1; seed <= 30; ++seed)
    {
        Canvas c = textLikeCanvas(seed);

        std::vector<std::vector<cv::Point>> theirs;
        cv::Mat m = c.mat();
        cv::findContours(m, theirs, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

        const auto mine = findContours(c.view(), Retrieval::External);
        EXPECT_EQ(mine.size(), theirs.size()) << "seed " << seed << ": region count must be exact";
    }
}

TEST(GeomVsOpenCV, AreaAndBoundingBoxAgreeWithinTolerance)
{
    int32_t compared = 0;
    for (uint32_t seed = 1; seed <= 30; ++seed)
    {
        Canvas c = textLikeCanvas(seed);

        std::vector<std::vector<cv::Point>> theirs;
        cv::Mat m = c.mat();
        cv::findContours(m, theirs, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
        auto mine = findContours(c.view(), Retrieval::External);
        if (mine.size() != theirs.size())
        {
            continue; // the count test above owns that failure
        }

        // Both are produced in raster order of the starting pixel, but
        // match by bounding box rather than by index: an ordering
        // difference is not a geometry difference.
        for (const auto &t : theirs)
        {
            const cv::Rect tb = cv::boundingRect(t);
            const auto best = std::min_element(mine.begin(), mine.end(),
                                               [&](const std::vector<Point> &a, const std::vector<Point> &b)
                                               {
                                                   const Rect ra = boundingRect(a);
                                                   const Rect rb = boundingRect(b);
                                                   return std::abs(ra.x - tb.x) + std::abs(ra.y - tb.y) <
                                                          std::abs(rb.x - tb.x) + std::abs(rb.y - tb.y);
                                               });
            ASSERT_NE(best, mine.end());
            const Rect mb = boundingRect(*best);
            EXPECT_LE(std::abs(mb.x - tb.x), 1) << "seed " << seed;
            EXPECT_LE(std::abs(mb.y - tb.y), 1) << "seed " << seed;
            EXPECT_LE(std::abs(mb.width - tb.width), 1) << "seed " << seed;
            EXPECT_LE(std::abs(mb.height - tb.height), 1) << "seed " << seed;

            const double ta = areaOf(t);
            const double ma = std::abs(contourArea(*best));
            EXPECT_LE(std::abs(ma - ta), std::max(1.0, ta * 0.01))
                << "seed " << seed << ": area " << ma << " vs OpenCV " << ta;
            ++compared;
        }
    }
    EXPECT_GT(compared, 100) << "the comparison must actually have run on a useful number of regions";
}

TEST(GeomVsOpenCV, MinAreaRectAgreesWithinTolerance)
{
    int32_t compared = 0;
    for (uint32_t seed = 1; seed <= 30; ++seed)
    {
        Canvas c = textLikeCanvas(seed);
        std::vector<std::vector<cv::Point>> theirs;
        cv::Mat m = c.mat();
        cv::findContours(m, theirs, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

        for (const auto &t : theirs) //-V1078
        {
            if (t.size() < 3)
            {
                continue;
            }
            std::vector<Point> pts;
            pts.reserve(t.size());
            for (const cv::Point &p : t)
            {
                pts.push_back(Point{p.x, p.y});
            }

            cv::Point2f box[4];
            cv::minAreaRect(t).points(box);
            const Quad q = minAreaRect(pts);
            EXPECT_TRUE(cornersAgree(q, box, 1.5f)) << "seed " << seed << ": min-area rect corners drifted past 1.5 px";
            ++compared;
        }
    }
    EXPECT_GT(compared, 100);
}

TEST(GeomVsOpenCV, HolesAreFoundTheSameWay)
{
    for (uint32_t seed = 1; seed <= 20; ++seed)
    {
        Canvas c = textLikeCanvas(seed);
        std::vector<std::vector<cv::Point>> theirs;
        cv::Mat m = c.mat();
        cv::findContours(m, theirs, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);
        EXPECT_EQ(findContours(c.view(), Retrieval::List).size(), theirs.size())
            << "seed " << seed << ": RETR_LIST must find the holes too";
    }
}
