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
#include "ocr/png_read.hh"

#include <cstring>
#include <string>
#include <vector>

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

/// The pixel at (@p x, @p y) of a three-channel image.
const std::uint8_t *at(const Raster::Image &image, int32_t x, int32_t y)
{
    return image.row(y) + static_cast<std::size_t>(x) * 3;
}

TEST(ImageUtils, RedStaysRed)
{
    const Raster::Image mat = captureToImage(solid(8, 8, 0, 0, 255));
    ASSERT_FALSE(mat.empty());
    EXPECT_EQ(mat.width, 8);
    EXPECT_EQ(mat.height, 8);
    EXPECT_EQ(mat.channels, 3);
    const std::uint8_t *pixel = at(mat, 0, 0);
    EXPECT_EQ(pixel[0], 0) << "Blue channel should be 0 for red";
    EXPECT_EQ(pixel[1], 0) << "Green channel should be 0 for red";
    EXPECT_EQ(pixel[2], 255) << "Red channel should be 255 for red";
}

TEST(ImageUtils, BlueStaysBlue)
{
    const Raster::Image mat = captureToImage(solid(8, 8, 255, 0, 0));
    ASSERT_FALSE(mat.empty());
    const std::uint8_t *pixel = at(mat, 7, 7);
    EXPECT_EQ(pixel[0], 255);
    EXPECT_EQ(pixel[1], 0);
    EXPECT_EQ(pixel[2], 0);
}

TEST(ImageUtils, TheStrideIsHonoured)
{
    // 5 pixels wide with rows of 32 bytes: 12 bytes of padding per row,
    // which must never be read as pixels.
    const Raster::Image mat = captureToImage(solid(5, 3, 10, 20, 30, 32));
    ASSERT_FALSE(mat.empty());
    EXPECT_EQ(mat.width, 5);
    EXPECT_EQ(mat.height, 3);
    for (int32_t y = 0; y < 3; ++y)
    {
        for (int32_t x = 0; x < 5; ++x)
        {
            const std::uint8_t *p = at(mat, x, y);
            ASSERT_EQ(p[0], 10) << x << "," << y;
            ASSERT_EQ(p[1], 20) << x << "," << y;
            ASSERT_EQ(p[2], 30) << x << "," << y;
        }
    }
}

TEST(ImageUtils, AnEmptyCaptureIsAnEmptyImage)
{
    EXPECT_TRUE(captureToImage(Image{}).empty());
}

#ifndef OCR_TEST_DATA_DIR
#define OCR_TEST_DATA_DIR "tests/data"
#endif

// The fixtures' PNGs read without OpenCV (spec 019). While OpenCV was here
// this compared every fixture with cv::imread, byte for byte, and they were
// identical; what that proved is kept as each one's size and checksum, so a
// change to the reader that changes a pixel fails here, not in a reading.
TEST(PngRead, ReadsEveryFixtureAsBefore)
{
    struct Fixture
    {
        const char *file;
        int32_t width;
        int32_t height;
        uint64_t checksum; ///< FNV-1a over the BGR bytes
    };
    const Fixture fixtures[] = {
        {"ocr_test.png", 702, 94, 0x691cf9f77c662900ull},
        {"ocr_test_vertical.png", 344, 529, 0x6da8c3e2572f47d1ull},
        {"ocr/article_dense/image.png", 2035, 582, 0x77913077bbfd11baull},
        {"ocr/large_text/image.png", 939, 704, 0x823fe7c26530f5fcull},
        {"ocr/large_text2/image.png", 1301, 743, 0x566c098e1f6f7474ull},
        {"ocr/subtitle_line/image.png", 897, 123, 0x18f2daee88c455c5ull},
        {"ocr/tategaki/image.png", 551, 302, 0xd655d75b984d7df4ull},
    };
    for (const Fixture &f : fixtures)
    {
        const std::string file = std::string(OCR_TEST_DATA_DIR) + "/" + f.file;
        SCOPED_TRACE(file);
        std::string why;
        const Raster::Image image = readPngAsBgr(file, &why);
        ASSERT_FALSE(image.empty()) << why;
        EXPECT_EQ(image.width, f.width);
        EXPECT_EQ(image.height, f.height);
        EXPECT_EQ(image.channels, 3);
        uint64_t hash = 1469598103934665603ull;
        for (const uint8_t byte : image.px)
        {
            hash = (hash ^ byte) * 1099511628211ull;
        }
        EXPECT_EQ(hash, f.checksum);
    }
}

TEST(PngRead, RefusesWhatItCannotReadAndSaysWhy)
{
    std::string why;
    EXPECT_TRUE(readPngAsBgr(std::string(OCR_TEST_DATA_DIR) + "/no-such-file.png", &why).empty());
    EXPECT_NE(why.find("cannot open"), std::string::npos) << why;
}

#endif // KAIWA_HAS_PADDLEOCR
