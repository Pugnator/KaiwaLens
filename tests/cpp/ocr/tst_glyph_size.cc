/**
 * @file tst_glyph_size.cc
 * @brief How tall a recognised line's glyphs are, measured in the image
 *        (spec 036 US2): synthetic lines whose ink height is known.
 */
#include <cstdint>
#include <gtest/gtest.h>

#include <opencv2/imgproc.hpp>

#include "ocr/postprocess.hh"

using Kaiwa::OCR::measureGlyphSize;

namespace
{
/// A crop @p rows tall of light ground with dark "glyphs" (blocks with gaps
/// between them, as characters are) spanning rows [@p top, @p top + @p ink).
cv::Mat line(int32_t rows, int32_t top, int32_t ink, bool lightOnDark = false)
{
    const cv::Scalar ground = lightOnDark ? cv::Scalar(30, 30, 30) : cv::Scalar(235, 235, 235);
    const cv::Scalar glyph = lightOnDark ? cv::Scalar(240, 240, 240) : cv::Scalar(20, 20, 20);
    cv::Mat img(rows, 240, CV_8UC3, ground);
    for (int32_t x = 10; x + 20 < img.cols; x += 28)
    {
        cv::rectangle(img, cv::Point(x, top), cv::Point(x + 19, top + ink - 1), glyph, cv::FILLED);
    }
    return img;
}
} // namespace

TEST(GlyphSize, DarkTextOnLight)
{
    EXPECT_NEAR(measureGlyphSize(line(60, 20, 20)), 20.f, 1.f);
}

TEST(GlyphSize, LightTextOnDark)
{
    EXPECT_NEAR(measureGlyphSize(line(60, 18, 24, true)), 24.f, 1.f);
}

TEST(GlyphSize, SpecksDoNotWidenIt)
{
    cv::Mat img = line(60, 20, 20);
    // Two single-pixel specks well above and below the line.
    img.at<cv::Vec3b>(3, 50) = cv::Vec3b(0, 0, 0);
    img.at<cv::Vec3b>(55, 120) = cv::Vec3b(0, 0, 0);
    EXPECT_NEAR(measureGlyphSize(img), 20.f, 1.f);
}

TEST(GlyphSize, ASliverAtTheEdgeIsNotTheLine)
{
    // The bottom of the line above, cut by the crop, at its top edge.
    cv::Mat img = line(70, 30, 26);
    cv::rectangle(img, cv::Point(0, 0), cv::Point(img.cols - 1, 3), cv::Scalar(20, 20, 20), cv::FILLED);
    EXPECT_NEAR(measureGlyphSize(img), 26.f, 1.f);
}

TEST(GlyphSize, NothingToMeasure)
{
    EXPECT_EQ(measureGlyphSize(cv::Mat()), 0.f);
    EXPECT_EQ(measureGlyphSize(cv::Mat(2, 50, CV_8UC3, cv::Scalar(200, 200, 200))), 0.f);
}
