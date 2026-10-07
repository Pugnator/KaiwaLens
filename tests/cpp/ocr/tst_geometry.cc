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
 * This file was that validation, in two halves. The first asserts against
 * shapes whose answers are known by hand: a differential test alone would
 * pass if both implementations were wrong the same way.
 *
 * The second half was differential, against OpenCV, with the tolerance
 * stated in `geometry.hh` and fixed before the code was written - contour
 * count exact, area within 1% or 1 px², bounding box within 1 px,
 * min-area-rect corners within 1.5 px. It held from 2026-09-22 until OpenCV
 * left the tree on 2026-10-07 (specs/019-opencv-free-ocr). What it proved
 * is kept as the contour counts it agreed on, over the same thirty
 * text-like images.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "ocr/geometry.hh"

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

/* ── Half two: what agreed with OpenCV ─────────────────────────────── */

TEST(GeomFrozen, ContourCountsOpenCVAgreedOn)
{
    // Region counts on textLikeCanvas(seed), outer borders only and every
    // border: equal to cv::findContours with RETR_EXTERNAL and RETR_LIST for
    // as long as OpenCV was here to ask. A dropped or invented region is not
    // a rounding difference, so the count is exact.
    struct Counts
    {
        uint32_t seed;
        std::size_t external;
        std::size_t list;
    };
    const Counts expected[] = {
        {1u, 11, 15},  {2u, 14, 15},  {3u, 10, 11},  {4u, 8, 11},   {5u, 8, 10},   {6u, 11, 15},
        {7u, 8, 10},   {8u, 6, 6},    {9u, 8, 9},    {10u, 8, 8},   {11u, 15, 15}, {12u, 14, 18},
        {13u, 10, 11}, {14u, 13, 15}, {15u, 8, 9},   {16u, 11, 15}, {17u, 6, 8},   {18u, 10, 11},
        {19u, 12, 13}, {20u, 10, 13}, {21u, 12, 14}, {22u, 9, 10},  {23u, 6, 7},   {24u, 11, 13},
        {25u, 10, 13}, {26u, 12, 12}, {27u, 8, 9},   {28u, 9, 9},   {29u, 15, 15}, {30u, 9, 11},
    };
    for (const Counts &c : expected)
    {
        const Canvas canvas = textLikeCanvas(c.seed);
        EXPECT_EQ(findContours(canvas.view(), Retrieval::External).size(), c.external) << "seed " << c.seed;
        EXPECT_EQ(findContours(canvas.view(), Retrieval::List).size(), c.list) << "seed " << c.seed;
    }
}
