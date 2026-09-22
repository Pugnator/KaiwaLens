/**
 * @file tst_raster.cc
 * @brief The mask operations, against known answers and against OpenCV
 *        (spec 019, step 3).
 *
 * Same shape as tst_geometry.cc and for the same reason: a differential test
 * alone passes when both sides are wrong together, so the answers that can be
 * worked out by hand are asserted by hand first.
 *
 * The elliptical kernel is the one place here where matching OpenCV is the
 * requirement rather than a convenience. Its shape is not a definition of an
 * ellipse, it is OpenCV's rasterisation of one, and the detector's unclip
 * ratio was tuned against that footprint. So it is compared cell for cell.
 */

#include <gtest/gtest.h>

#include "ocr/raster.hpp"

#include <opencv2/imgproc.hpp>

#include <utility>
#include <vector>

using namespace Kaiwa::OCR;
using Raster::Mask;

namespace
{

cv::Mat toMat(const Mask &m)
{
    cv::Mat out(m.height, m.width, CV_8UC1);
    for (int y = 0; y < m.height; ++y)
    {
        for (int x = 0; x < m.width; ++x)
        {
            out.at<uint8_t>(y, x) = m.at(x, y);
        }
    }
    return out;
}

int countSet(const Mask &m)
{
    int n = 0;
    for (uint8_t v : m.px)
    {
        n += v != 0 ? 1 : 0;
    }
    return n;
}

/// How many pixels the two disagree on.
int disagreement(const Mask &mine, const cv::Mat &theirs)
{
    int n = 0;
    for (int y = 0; y < mine.height; ++y)
    {
        for (int x = 0; x < mine.width; ++x)
        {
            const bool a = mine.at(x, y) != 0;
            const bool b = theirs.at<uint8_t>(y, x) != 0;
            n += (a != b) ? 1 : 0;
        }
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

TEST(RasterKernel, MatchesOpenCVCellForCell)
{
    for (int size : {1, 3, 5, 7, 9, 11, 15, 21, 31})
    {
        const auto mine = Raster::ellipseKernel(size);
        const cv::Mat theirs = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(size, size));
        ASSERT_EQ(static_cast<int>(mine.size()), theirs.rows * theirs.cols) << "size " << size;
        for (int y = 0; y < theirs.rows; ++y)
        {
            for (int x = 0; x < theirs.cols; ++x)
            {
                EXPECT_EQ(mine[static_cast<std::size_t>(y) * size + x] != 0, theirs.at<uint8_t>(y, x) != 0)
                    << "size " << size << " at " << x << "," << y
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

/* ── The same answers as OpenCV ───────────────────────────────────── */

TEST(RasterVsOpenCV, DilationMatchesOnRealShapes)
{
    for (int size : {3, 5, 7, 9, 15})
    {
        Mask mine(40, 30);
        // A blob and a stroke, which is what an unclip mask holds.
        for (int y = 8; y < 18; ++y)
        {
            for (int x = 5; x < 20; ++x)
            {
                mine.at(x, y) = 255;
            }
        }
        for (int i = 0; i < 10; ++i)
        {
            mine.at(25 + i, 5 + i) = 255;
        }

        cv::Mat theirs = toMat(mine);
        const cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(size, size));
        cv::dilate(theirs, theirs, kernel);

        Raster::dilate(mine, Raster::ellipseKernel(size), size);
        EXPECT_EQ(disagreement(mine, theirs), 0) << "kernel " << size << ": dilation must agree exactly";
    }
}

TEST(RasterVsOpenCV, PolygonFillAgreesWithinAPixelOfEdge)
{
    // Quadrilaterals like the ones the unclip step fills: rectangles,
    // rotated boxes, and a long thin one.
    const std::vector<std::vector<Geom::Point>> shapes = {
        {{4, 4}, {30, 4}, {30, 20}, {4, 20}},
        {{18, 3}, {33, 15}, {20, 27}, {5, 15}},
        {{2, 12}, {36, 10}, {36, 14}, {2, 16}},
        {{10, 5}, {28, 8}, {25, 24}, {7, 20}},
    };

    for (std::size_t i = 0; i < shapes.size(); ++i)
    {
        Mask mine(40, 30);
        Raster::fillPolygon(mine, shapes[i]);

        cv::Mat theirs = cv::Mat::zeros(30, 40, CV_8UC1);
        std::vector<cv::Point> cvPts;
        for (const Geom::Point &p : shapes[i])
        {
            cvPts.emplace_back(p.x, p.y);
        }
        std::vector<std::vector<cv::Point>> polys = {cvPts};
        cv::fillPoly(theirs, polys, 255);

        // Not required to be identical: a fill rule is a convention about
        // which side of an edge a boundary pixel belongs to, and the two
        // conventions differ at the edge. What matters is that the mask
        // covers the same region - it is used to AVERAGE a score over it,
        // so a rim of pixels either way moves the mean by a fraction.
        const int differ = disagreement(mine, theirs);
        const int area = cv::countNonZero(theirs);
        EXPECT_LE(differ, std::max(4, area / 10))
            << "shape " << i << ": " << differ << " pixels differ out of " << area;
    }
}

/* ── Colour conversion and resize (step 3c) ───────────────────────── */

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
    for (int i = 0; i < 16; ++i)
    {
        src[i] = static_cast<uint8_t>(i * 16);
    }
    const Raster::Image same = Raster::resizeBilinear(Raster::ImageView{src.data(), 4, 4, 1, 4}, 4, 4);
    for (int i = 0; i < 16; ++i)
    {
        EXPECT_EQ(same.px[i], src[i]) << "identity resize must not move anything, at " << i;
    }

    EXPECT_TRUE(Raster::resizeBilinear(Raster::ImageView{}, 4, 4).empty());
    EXPECT_TRUE(Raster::resizeBilinear(Raster::ImageView{src.data(), 4, 4, 1, 4}, 0, 4).empty());
}

TEST(RasterVsOpenCV, ResizeAgreesCloselyEnoughForADetector)
{
    // The shapes the detector actually asks for: a capture scaled down to
    // a multiple of 32, and a crop scaled to a fixed recogniser height.
    const std::vector<std::pair<cv::Size, cv::Size>> cases = {
        {{200, 150}, {96, 64}}, {{64, 48}, {192, 144}}, {{300, 40}, {320, 48}}, {{120, 90}, {120, 90}}};

    for (std::size_t i = 0; i < cases.size(); ++i)
    {
        const cv::Size from = cases[i].first;
        const cv::Size to = cases[i].second;

        cv::Mat src(from.height, from.width, CV_8UC3);
        uint32_t s = static_cast<uint32_t>(i) + 1;
        for (int y = 0; y < from.height; ++y)
        {
            for (int x = 0; x < from.width; ++x)
            {
                // Structure rather than noise: an image of pure noise
                // resizes to mush and would hide a real disagreement.
                const uint8_t v = static_cast<uint8_t>((x * 3 + y * 5) % 256);
                src.at<cv::Vec3b>(y, x) = cv::Vec3b(v, static_cast<uint8_t>(255 - v), static_cast<uint8_t>(v / 2));
            }
        }
        (void)s;

        cv::Mat theirs;
        cv::resize(src, theirs, to, 0, 0, cv::INTER_LINEAR);

        const Raster::Image mine = Raster::resizeBilinear(
            Raster::ImageView{src.data, from.width, from.height, 3, static_cast<int>(src.step)}, to.width, to.height);
        ASSERT_EQ(mine.width, to.width);
        ASSERT_EQ(mine.height, to.height);

        // Not bit-identical: OpenCV's INTER_LINEAR is a fixed-point
        // implementation and this is floating point, so the two round
        // differently in the last bit. What matters is that no pixel is
        // meaningfully different - the result feeds a network whose input
        // is then divided by 255 and normalised.
        int worst = 0;
        double total = 0.0;
        for (int y = 0; y < to.height; ++y)
        {
            for (int x = 0; x < to.width; ++x)
            {
                for (int c = 0; c < 3; ++c)
                {
                    const int a = mine.px[(static_cast<std::size_t>(y) * to.width + x) * 3 + c];
                    const int b = theirs.at<cv::Vec3b>(y, x)[c];
                    worst = std::max(worst, std::abs(a - b));
                    total += std::abs(a - b);
                }
            }
        }
        const double mean = total / (static_cast<double>(to.width) * to.height * 3);
        EXPECT_LE(worst, 2) << "case " << i << ": a pixel differs by " << worst << " levels";
        EXPECT_LT(mean, 0.5) << "case " << i << ": mean difference " << mean << " levels";
    }
}
