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

#include <cstdint>
#include <gtest/gtest.h>

#include "ocr/raster.hh"

#include <opencv2/imgproc.hpp>
#if __has_include(<opencv2/geometry.hpp>)
// OpenCV 5 moved getPerspectiveTransform out of imgproc (#330).
#include <opencv2/geometry.hpp>
#endif

#include <array>
#include <utility>
#include <vector>

using namespace Kaiwa::OCR;
using Raster::Mask;

namespace
{

cv::Mat toMat(const Mask &m)
{
    cv::Mat out(m.height, m.width, CV_8UC1);
    for (int32_t y = 0; y < m.height; ++y)
    {
        for (int32_t x = 0; x < m.width; ++x)
        {
            out.at<uint8_t>(y, x) = m.at(x, y);
        }
    }
    return out;
}

int32_t countSet(const Mask &m)
{
    int32_t n = 0;
    for (uint8_t v : m.px)
    {
        n += v != 0 ? 1 : 0;
    }
    return n;
}

/// How many pixels the two disagree on.
int32_t disagreement(const Mask &mine, const cv::Mat &theirs)
{
    int32_t n = 0;
    for (int32_t y = 0; y < mine.height; ++y)
    {
        for (int32_t x = 0; x < mine.width; ++x)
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
    for (int32_t size : {1, 3, 5, 7, 9, 11, 15, 21, 31})
    {
        const auto mine = Raster::ellipseKernel(size);
        const cv::Mat theirs = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(size, size));
        ASSERT_EQ(static_cast<int32_t>(mine.size()), theirs.rows * theirs.cols) << "size " << size;
        for (int32_t y = 0; y < theirs.rows; ++y)
        {
            for (int32_t x = 0; x < theirs.cols; ++x)
            {
                EXPECT_EQ(
                    mine[static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)] !=
                        0,
                    theirs.at<uint8_t>(y, x) != 0)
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
    for (int32_t size : {3, 5, 7, 9, 15})
    {
        Mask mine(40, 30);
        // A blob and a stroke, which is what an unclip mask holds.
        for (int32_t y = 8; y < 18; ++y)
        {
            for (int32_t x = 5; x < 20; ++x)
            {
                mine.at(x, y) = 255;
            }
        }
        for (int32_t i = 0; i < 10; ++i)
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
        const int32_t differ = disagreement(mine, theirs);
        const int32_t area = cv::countNonZero(theirs);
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
        for (int32_t y = 0; y < from.height; ++y)
        {
            for (int32_t x = 0; x < from.width; ++x)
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
            Raster::ImageView{src.data, from.width, from.height, 3, static_cast<int32_t>(src.step)}, to.width,
            to.height);
        ASSERT_EQ(mine.width, to.width);
        ASSERT_EQ(mine.height, to.height);

        // Not bit-identical: OpenCV's INTER_LINEAR is a fixed-point
        // implementation and this is floating point, so the two round
        // differently in the last bit. What matters is that no pixel is
        // meaningfully different - the result feeds a network whose input
        // is then divided by 255 and normalised.
        int32_t worst = 0;
        double total = 0.0;
        for (int32_t y = 0; y < to.height; ++y)
        {
            for (int32_t x = 0; x < to.width; ++x)
            {
                for (int32_t c = 0; c < 3; ++c)
                {
                    const int32_t a = mine.px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(to.width) +
                                               static_cast<std::size_t>(x)) *
                                                  3 +
                                              static_cast<std::size_t>(c)];
                    const int32_t b = theirs.at<cv::Vec3b>(y, x)[c];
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

/* ── The perspective warp (step 4) ────────────────────────────────── */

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

TEST(RasterVsOpenCV, WarpAgreesOnRotatedTextBoxes)
{
    // The shapes cropTextRegion is handed: upright, rotated a little, and
    // a genuine trapezoid from a photographed page.
    const std::vector<std::array<cv::Point2f, 4>> quads = {
        {cv::Point2f{10, 10}, cv::Point2f{70, 10}, cv::Point2f{70, 30}, cv::Point2f{10, 30}},
        {cv::Point2f{12, 14}, cv::Point2f{71, 8}, cv::Point2f{74, 28}, cv::Point2f{15, 34}},
        {cv::Point2f{8, 20}, cv::Point2f{72, 6}, cv::Point2f{78, 26}, cv::Point2f{11, 38}},
    };

    cv::Mat src(60, 100, CV_8UC3);
    for (int32_t y = 0; y < src.rows; ++y)
    {
        for (int32_t x = 0; x < src.cols; ++x)
        {
            const uint8_t v = static_cast<uint8_t>((x * 7 + y * 11) % 256);
            src.at<cv::Vec3b>(y, x) = cv::Vec3b(v, static_cast<uint8_t>(255 - v), static_cast<uint8_t>((x + y) % 256));
        }
    }

    for (std::size_t i = 0; i < quads.size(); ++i)
    {
        const auto &q = quads[i];
        const int32_t w = 48;
        const int32_t h = 20;
        const std::vector<cv::Point2f> from(q.begin(), q.end());
        const std::vector<cv::Point2f> to = {{0.f, 0.f},
                                             {static_cast<float>(w - 1), 0.f},
                                             {static_cast<float>(w - 1), static_cast<float>(h - 1)},
                                             {0.f, static_cast<float>(h - 1)}};

        cv::Mat theirs;
        cv::warpPerspective(src, theirs, cv::getPerspectiveTransform(from, to), cv::Size(w, h), cv::INTER_LINEAR,
                            cv::BORDER_REPLICATE);

        // Ours solves the reverse map directly rather than inverting the
        // forward one, which is the same map with one fewer step: crop -> quad.
        Geom::PointF gQuad[4];
        Geom::PointF gCrop[4];
        for (std::size_t k = 0; k < 4; ++k)
        {
            gQuad[k] = Geom::PointF{q[k].x, q[k].y};
            gCrop[k] = Geom::PointF{to[k].x, to[k].y};
        }
        Raster::Perspective toSrc;
        ASSERT_TRUE(Raster::solvePerspective(gCrop, gQuad, toSrc)) << "quad " << i;

        const Raster::Image mine = Raster::warpPerspective(
            Raster::ImageView{src.data, src.cols, src.rows, 3, static_cast<int32_t>(src.step)}, toSrc, w, h);

        int32_t worst = 0;
        double total = 0.0;
        for (int32_t y = 0; y < h; ++y)
        {
            for (int32_t x = 0; x < w; ++x)
            {
                for (int32_t c = 0; c < 3; ++c)
                {
                    const int32_t a = mine.row(y)[static_cast<std::size_t>(x) * 3 + static_cast<std::size_t>(c)];
                    const int32_t b = theirs.at<cv::Vec3b>(y, x)[c];
                    worst = std::max(worst, std::abs(a - b));
                    total += std::abs(a - b);
                }
            }
        }
        const double mean = total / (static_cast<double>(w) * h * 3);
        // Same reasoning as the resize: OpenCV's INTER_LINEAR is
        // fixed-point and this is not, so they round apart in the last
        // bit. The bound is what matters, and this image has a hard
        // gradient in every direction so a real disagreement would be
        // large rather than marginal.
        EXPECT_LE(worst, 2) << "quad " << i << ": a pixel differs by " << worst << " levels";
        EXPECT_LT(mean, 0.5) << "quad " << i << ": mean difference " << mean;
    }
}
