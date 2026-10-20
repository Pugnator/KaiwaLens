/**
 * @file tst_raster.cc
 * @brief The pixel operations, against known answers (spec 019).
 *
 * Each of these was also compared with OpenCV, differentially, for as long
 * as OpenCV was in the tree: the kernel cell for cell, the dilation exactly,
 * the polygon fill within a rim of edge pixels, the resize and the warp
 * within two levels, and the quarter turn, the grey conversion and Otsu's
 * threshold exactly. All of them agreed on 2026-10-07, and OpenCV left that
 * day (specs/019-opencv-free-ocr). What stays is what can be worked out by
 * hand, and OpenCV's elliptical kernel, frozen: that footprint is the one
 * place where matching OpenCV is a requirement, because the detector's
 * unclip ratio was tuned against it.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "ocr/raster.hh"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>
#include <vector>

using namespace Kaiwa::OCR;
using Raster::Mask;

namespace
{

int32_t countSet(const Mask &m)
{
    int32_t n = 0;
    for (uint8_t v : m.px)
    {
        n += v != 0 ? 1 : 0;
    }
    return n;
}

} // namespace

/* ── Known answers ────────────────────────────────────────────────── */

TEST(RasterFill, ARectangleFillsItsOwnArea)
{
    Mask m(20, 20);
    // A polygon over pixel CENTRES from (4,4) to (13,13) covers 10x10
    // pixels, because both endpoints are inside the shape.
    Raster::fillPolygon(m, {{4, 4}, {13, 4}, {13, 13}, {4, 13}});
    EXPECT_EQ(countSet(m), 100);
    EXPECT_NE(m.at(4, 4), 0);
    EXPECT_NE(m.at(13, 13), 0);
    EXPECT_EQ(m.at(3, 4), 0);
    EXPECT_EQ(m.at(14, 13), 0);
}

TEST(RasterFill, DegenerateInputFillsNothingAndDoesNotCrash)
{
    Mask m(10, 10);
    Raster::fillPolygon(m, {});
    Raster::fillPolygon(m, {{1, 1}});
    Raster::fillPolygon(m, {{1, 1}, {5, 5}});
    EXPECT_EQ(countSet(m), 0) << "fewer than three points is not a polygon";

    // Clipped, not rejected: the caller shifts polygons into a local frame
    // and rounding can put a vertex outside it.
    Raster::fillPolygon(m, {{-5, -5}, {5, -5}, {5, 5}, {-5, 5}});
    EXPECT_GT(countSet(m), 0);
    EXPECT_NE(m.at(0, 0), 0);
}

TEST(RasterKernel, KeepsOpenCVsFootprint)
{
    // cv::getStructuringElement(MORPH_ELLIPSE)'s rows, as half-widths about
    // the centre column: row y is set over [size/2 - dx, size/2 + dx]. Taken
    // from OpenCV's own arithmetic, and equal cell for cell to what OpenCV
    // gave while it was here.
    struct Footprint
    {
        int32_t size;
        std::vector<int32_t> halfWidth;
    };
    const std::vector<Footprint> footprints = {
        {1, {0}},
        {3, {0, 1, 0}},
        {5, {0, 2, 2, 2, 0}},
        {7, {0, 2, 3, 3, 3, 2, 0}},
        {9, {0, 3, 3, 4, 4, 4, 3, 3, 0}},
        {11, {0, 3, 4, 5, 5, 5, 5, 5, 4, 3, 0}},
        {15, {0, 4, 5, 6, 6, 7, 7, 7, 7, 7, 6, 6, 5, 4, 0}},
        {21, {0, 4, 6, 7, 8, 9, 9, 10, 10, 10, 10, 10, 10, 10, 9, 9, 8, 7, 6, 4, 0}},
        {31, {0,  5,  7,  9,  10, 11, 12, 13, 13, 14, 14, 14, 15, 15, 15, 15,
              15, 15, 15, 14, 14, 14, 13, 13, 12, 11, 10, 9,  7,  5,  0}},
    };
    for (const Footprint &f : footprints)
    {
        const auto mine = Raster::ellipseKernel(f.size);
        ASSERT_EQ(static_cast<int32_t>(mine.size()), f.size * f.size) << "size " << f.size;
        const int32_t centre = f.size / 2;
        for (int32_t y = 0; y < f.size; ++y)
        {
            const int32_t dx = f.halfWidth[static_cast<std::size_t>(y)];
            for (int32_t x = 0; x < f.size; ++x)
            {
                const bool expected = x >= centre - dx && x <= centre + dx;
                EXPECT_EQ(mine[static_cast<std::size_t>(y) * static_cast<std::size_t>(f.size) +
                               static_cast<std::size_t>(x)] != 0,
                          expected)
                    << "size " << f.size << " at " << x << "," << y
                    << ": the unclip ratio was tuned against OpenCV's exact footprint";
            }
        }
    }
}

TEST(RasterMean, AveragesOnlyWhereTheMaskIs)
{
    Mask m(4, 4);
    m.at(0, 0) = 255;
    m.at(1, 0) = 255;
    std::vector<float> values(16, 100.0f);
    values[0] = 1.0f;
    values[1] = 3.0f;
    EXPECT_FLOAT_EQ(Raster::maskedMean(values.data(), 4, 4, 4, m), 2.0f);

    Mask empty(4, 4);
    EXPECT_FLOAT_EQ(Raster::maskedMean(values.data(), 4, 4, 4, empty), 0.0f)
        << "nothing masked in is zero, not NaN: the caller compares it to a threshold";
    EXPECT_FLOAT_EQ(Raster::maskedMean(nullptr, 4, 4, 4, m), 0.0f);
}

TEST(RasterDilate, GrowsAndLeavesEmptyAlone)
{
    Mask m(11, 11);
    m.at(5, 5) = 255;
    const auto k = Raster::ellipseKernel(3);
    Raster::dilate(m, k, 3);
    EXPECT_GT(countSet(m), 1);
    EXPECT_NE(m.at(5, 4), 0);
    EXPECT_NE(m.at(4, 5), 0);

    Mask empty(8, 8);
    Raster::dilate(empty, k, 3);
    EXPECT_EQ(countSet(empty), 0) << "dilating nothing produces nothing";
}

// A 0/255 mask under an elliptical kernel takes dilate's running-count path;
// it must give exactly what the kernel, cell by cell, gives.
TEST(RasterDilate, BinaryMaskMatchesCellByCell)
{
    const auto reference = [](const Mask &src, const std::vector<uint8_t> &kernel, int32_t size)
    {
        Mask out(src.width, src.height);
        const int32_t anchor = size / 2;
        for (int32_t y = 0; y < src.height; ++y)
        {
            for (int32_t x = 0; x < src.width; ++x)
            {
                uint8_t best = 0;
                for (int32_t ky = 0; ky < size; ++ky)
                {
                    for (int32_t kx = 0; kx < size; ++kx)
                    {
                        const int32_t sx = x + kx - anchor;
                        const int32_t sy = y + ky - anchor;
                        if (kernel[static_cast<std::size_t>(ky * size + kx)] != 0 && sx >= 0 && sy >= 0 &&
                            sx < src.width && sy < src.height)
                        {
                            best = (std::max)(best, src.px[static_cast<std::size_t>(sy * src.width + sx)]);
                        }
                    }
                }
                out.at(x, y) = best;
            }
        }
        return out;
    };

    uint32_t seed = 12345;
    const auto next = [&seed]()
    {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 16;
    };
    for (const int32_t size : {1, 3, 7, 21, 31, 61})
    {
        // Sparse specks and solid blocks, some touching the border.
        Mask m(57, 23);
        for (int32_t i = 0; i < 12; ++i)
        {
            const int32_t x0 = static_cast<int32_t>(next() % 57);
            const int32_t y0 = static_cast<int32_t>(next() % 23);
            const int32_t w = 1 + static_cast<int32_t>(next() % 9);
            const int32_t h = 1 + static_cast<int32_t>(next() % 5);
            for (int32_t y = y0; y < (std::min)(23, y0 + h); ++y)
            {
                for (int32_t x = x0; x < (std::min)(57, x0 + w); ++x)
                {
                    m.at(x, y) = 255;
                }
            }
        }
        const auto kernel = Raster::ellipseKernel(size);
        const Mask expected = reference(m, kernel, size);
        Raster::dilate(m, kernel, size);
        EXPECT_EQ(m.px, expected.px) << "kernel size " << size;
    }

    // A grey value keeps the general path, and its value.
    Mask grey(9, 9);
    grey.at(4, 4) = 128;
    Raster::dilate(grey, Raster::ellipseKernel(3), 3);
    EXPECT_EQ(grey.at(4, 3), 128);
    EXPECT_EQ(grey.at(3, 3), 0);
}

/* ── The same answers as OpenCV ───────────────────────────────────── */

TEST(RasterConvert, DropsAlphaAndSpreadsGrey)
{
    // BGRA in, BGR out, alpha gone.
    const std::vector<uint8_t> bgra = {1, 2, 3, 200, 4, 5, 6, 201};
    const Raster::Image three = Raster::toThreeChannel(Raster::ImageView{bgra.data(), 2, 1, 4, 8});
    ASSERT_EQ(three.channels, 3);
    ASSERT_EQ(three.width, 2);
    EXPECT_EQ(three.px[0], 1);
    EXPECT_EQ(three.px[2], 3);
    EXPECT_EQ(three.px[3], 4) << "the alpha byte must not have been carried through";
    EXPECT_EQ(three.px[5], 6);

    // Grey in, the same value across all three out.
    const std::vector<uint8_t> grey = {77, 88};
    const Raster::Image spread = Raster::toThreeChannel(Raster::ImageView{grey.data(), 2, 1, 1, 2});
    EXPECT_EQ(spread.px[0], 77);
    EXPECT_EQ(spread.px[1], 77);
    EXPECT_EQ(spread.px[2], 77);
    EXPECT_EQ(spread.px[3], 88);

    EXPECT_TRUE(Raster::toThreeChannel(Raster::ImageView{}).empty());
}

TEST(RasterResize, KnownAnswersAndDegenerateInput)
{
    // Same size in and out: every pixel survives unchanged. This is the
    // case that catches a wrong sampling convention, because any offset
    // shows up immediately as a smeared copy.
    std::vector<uint8_t> src(16);
    for (std::size_t i = 0; i < 16; ++i)
    {
        src[i] = static_cast<uint8_t>(i * 16);
    }
    const Raster::Image same = Raster::resizeBilinear(Raster::ImageView{src.data(), 4, 4, 1, 4}, 4, 4);
    for (std::size_t i = 0; i < 16; ++i)
    {
        EXPECT_EQ(same.px[i], src[i]) << "identity resize must not move anything, at " << i;
    }

    EXPECT_TRUE(Raster::resizeBilinear(Raster::ImageView{}, 4, 4).empty());
    EXPECT_TRUE(Raster::resizeBilinear(Raster::ImageView{src.data(), 4, 4, 1, 4}, 0, 4).empty());
}

TEST(RasterWarp, AnUprightCropIsTheRegionItself)
{
    // The commonest case by far: a detected box that is not rotated. The
    // warp must then be a plain copy of that rectangle, and any sampling
    // offset shows up here as a one-pixel shift.
    Raster::Image src(20, 12, 1);
    for (int32_t y = 0; y < 12; ++y)
    {
        for (int32_t x = 0; x < 20; ++x)
        {
            src.row(y)[x] = static_cast<uint8_t>(x * 10 + y);
        }
    }

    const Geom::PointF quad[4] = {{4.f, 2.f}, {13.f, 2.f}, {13.f, 8.f}, {4.f, 8.f}};
    const Geom::PointF dst[4] = {{0.f, 0.f}, {9.f, 0.f}, {9.f, 6.f}, {0.f, 6.f}};

    Raster::Perspective toSrc;
    ASSERT_TRUE(Raster::solvePerspective(dst, quad, toSrc)) << "destination back to source";

    const Raster::Image out = Raster::warpPerspective(src.view(), toSrc, 10, 7);
    ASSERT_EQ(out.width, 10);
    ASSERT_EQ(out.height, 7);
    for (int32_t y = 0; y < 7; ++y)
    {
        for (int32_t x = 0; x < 10; ++x)
        {
            EXPECT_EQ(out.row(y)[x], src.row(y + 2)[x + 4]) << "at " << x << "," << y;
        }
    }
}

TEST(RasterWarp, DegenerateQuadsAreRefusedNotGuessed)
{
    Raster::Perspective m;
    // Three points on a line: the system is singular.
    const Geom::PointF line[4] = {{0.f, 0.f}, {5.f, 0.f}, {10.f, 0.f}, {3.f, 4.f}};
    const Geom::PointF box[4] = {{0.f, 0.f}, {9.f, 0.f}, {9.f, 9.f}, {0.f, 9.f}};
    EXPECT_FALSE(Raster::solvePerspective(line, box, m));

    // Two coincident points, same reason.
    const Geom::PointF dup[4] = {{1.f, 1.f}, {1.f, 1.f}, {9.f, 9.f}, {1.f, 9.f}};
    EXPECT_FALSE(Raster::solvePerspective(dup, box, m));

    Raster::Perspective identity;
    EXPECT_TRUE(Raster::warpPerspective(Raster::ImageView{}, identity, 4, 4).empty());
}

// ── The quarter turn, grey and Otsu ────────────────────────────────────────

TEST(RasterRotate, AQuarterTurnCounterClockwise)
{
    // 3 wide, 2 tall, one channel:   a b c      turned:   c f
    //                                d e f                b e
    //                                                     a d
    Raster::Image src(3, 2, 1);
    const uint8_t values[] = {'a', 'b', 'c', 'd', 'e', 'f'};
    std::copy(std::begin(values), std::end(values), src.px.begin());
    const Raster::Image turned = Raster::rotateQuarterCounterClockwise(src.view());
    ASSERT_EQ(turned.width, 2);
    ASSERT_EQ(turned.height, 3);
    const std::vector<uint8_t> expected = {'c', 'f', 'b', 'e', 'a', 'd'};
    EXPECT_EQ(turned.px, expected);
    // Channels travel together.
    Raster::Image bgr(2, 1, 3);
    const uint8_t pixels[] = {1, 2, 3, 4, 5, 6};
    std::copy(std::begin(pixels), std::end(pixels), bgr.px.begin());
    const Raster::Image column = Raster::rotateQuarterCounterClockwise(bgr.view());
    ASSERT_EQ(column.width, 1);
    ASSERT_EQ(column.height, 2);
    EXPECT_EQ(column.px, (std::vector<uint8_t>{4, 5, 6, 1, 2, 3}));
    EXPECT_TRUE(Raster::rotateQuarterCounterClockwise(Raster::ImageView{}).empty());
}

TEST(RasterGray, OpenCVsWeightsAndRounding)
{
    // Pure blue, green, red, white, black, in BGR: what cv::cvtColor gives
    // them is 29, 150, 76, 255, 0 (0.114, 0.587, 0.299 in 14-bit fixed
    // point, rounded).
    Raster::Image src(5, 1, 3);
    const uint8_t pixels[] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255, 0, 0, 0};
    std::copy(std::begin(pixels), std::end(pixels), src.px.begin());
    const Mask gray = Raster::toGray(src.view());
    EXPECT_EQ(gray.px, (std::vector<uint8_t>{29, 150, 76, 255, 0}));
    // A fourth channel is ignored; one channel is copied.
    Raster::Image bgra(1, 1, 4);
    const uint8_t red[] = {0, 0, 255, 7};
    std::copy(std::begin(red), std::end(red), bgra.px.begin());
    EXPECT_EQ(Raster::toGray(bgra.view()).px, std::vector<uint8_t>{76});
    Raster::Image one(1, 1, 1);
    one.px[0] = 123;
    EXPECT_EQ(Raster::toGray(one.view()).px, std::vector<uint8_t>{123});
}

TEST(RasterOtsu, TheFirstLevelThatSeparatesBest)
{
    // Two tones: every split between them separates equally well, and the
    // first is taken - the darker tone itself, so "above" is the lighter.
    Mask twoTone(10, 2);
    for (std::size_t i = 0; i < twoTone.px.size(); ++i)
    {
        twoTone.px[i] = i % 2 == 0 ? 50 : 200;
    }
    EXPECT_EQ(Raster::otsuThreshold(twoTone), 50);
    // One tone: no split leaves both classes, and the answer is 0.
    Mask flat(4, 4);
    std::fill(flat.px.begin(), flat.px.end(), uint8_t{90});
    EXPECT_EQ(Raster::otsuThreshold(flat), 0);
    EXPECT_EQ(Raster::otsuThreshold(Mask{}), 0);
}
