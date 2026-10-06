#include <cstdint>
/// @file tst_image_utils.cc
/// @brief A platform capture as the recogniser's input (spec 026 T015).
///
/// The capture's pixels come from the platform as BGRA with a stride; the
/// models want BGR. These run on every system: the image is built here, so
/// no screen is read (constitution, automation safety).

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>
#include "ocr/image_utils.hh"

using namespace Kaiwa::OCR;
using Kaiwa::Platform::Image;

namespace
{
/// A @p width x @p height BGRA capture of one colour, rows padded to
/// @p stride bytes as a real capture's may be.
Image solid(int32_t width, int32_t height, std::uint8_t b, std::uint8_t g, std::uint8_t r, int32_t stride = 0)
{
    Image image;
    image.width = width;
    image.height = height;
    image.stride = stride > 0 ? stride : width * 4;
    image.pixels.assign(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(height),
                        0xEE); // padding shows if read
    for (int32_t y = 0; y < height; ++y)
    {
        for (int32_t x = 0; x < width; ++x)
        {
            std::uint8_t *px = image.pixels.data() +
                               static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride) +
                               static_cast<std::size_t>(x) * 4;
            px[0] = b;
            px[1] = g;
            px[2] = r;
            px[3] = 255;
        }
    }
    return image;
}
} // namespace

TEST(ImageUtils, RedStaysRed)
{
    const cv::Mat mat = imageToMat(solid(8, 8, 0, 0, 255));
    ASSERT_FALSE(mat.empty());
    EXPECT_EQ(mat.cols, 8);
    EXPECT_EQ(mat.rows, 8);
    EXPECT_EQ(mat.type(), CV_8UC3);
    const cv::Vec3b &pixel = mat.at<cv::Vec3b>(0, 0);
    EXPECT_EQ(pixel[0], 0) << "Blue channel should be 0 for red";
    EXPECT_EQ(pixel[1], 0) << "Green channel should be 0 for red";
    EXPECT_EQ(pixel[2], 255) << "Red channel should be 255 for red";
}

TEST(ImageUtils, BlueStaysBlue)
{
    const cv::Mat mat = imageToMat(solid(8, 8, 255, 0, 0));
    ASSERT_FALSE(mat.empty());
    const cv::Vec3b &pixel = mat.at<cv::Vec3b>(7, 7);
    EXPECT_EQ(pixel[0], 255);
    EXPECT_EQ(pixel[1], 0);
    EXPECT_EQ(pixel[2], 0);
}

TEST(ImageUtils, TheStrideIsHonoured)
{
    // 5 pixels wide with rows of 32 bytes: 12 bytes of padding per row,
    // which must never be read as pixels.
    const cv::Mat mat = imageToMat(solid(5, 3, 10, 20, 30, 32));
    ASSERT_FALSE(mat.empty());
    EXPECT_EQ(mat.cols, 5);
    EXPECT_EQ(mat.rows, 3);
    for (int32_t y = 0; y < 3; ++y)
    {
        for (int32_t x = 0; x < 5; ++x)
        {
            const cv::Vec3b &p = mat.at<cv::Vec3b>(y, x);
            ASSERT_EQ(p[0], 10) << x << "," << y;
            ASSERT_EQ(p[1], 20) << x << "," << y;
            ASSERT_EQ(p[2], 30) << x << "," << y;
        }
    }
}

TEST(ImageUtils, AnEmptyCaptureIsAnEmptyMat)
{
    EXPECT_TRUE(imageToMat(Image{}).empty());
}

#endif // KAIWA_HAS_PADDLEOCR
