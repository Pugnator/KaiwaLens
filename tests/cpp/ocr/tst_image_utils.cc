/// @file tst_image_utils.cc
/// @brief Unit tests for HBITMAP ↔ cv::Mat conversion utilities.
///
/// These tests exercise image_utils.hpp on Windows using GDI.
/// They're compiled only when KAIWA_HAS_PADDLEOCR is defined.

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include "ocr/image_utils.hpp"

using namespace Kaiwa::OCR;

// ──────────────────────────────────────────────────────────────────────
// Helper: create a known-content HBITMAP via GDI.
// Creates a 4×4 BGR bitmap with known pixel values.
// ──────────────────────────────────────────────────────────────────────
static HBITMAP createTestBitmap(int width, int height, COLORREF fillColor) {
    HDC hdc = ::GetDC(nullptr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = width;
    bmi.bmiHeader.biHeight      = -height;  // top-down
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hbmp = ::CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (hbmp && bits) {
        // Fill with colour (BGRA layout)
        BYTE b = GetBValue(fillColor);
        BYTE g = GetGValue(fillColor);
        BYTE r = GetRValue(fillColor);
        auto* px = static_cast<BYTE*>(bits);
        for (int i = 0; i < width * height; ++i) {
            px[i * 4 + 0] = b;
            px[i * 4 + 1] = g;
            px[i * 4 + 2] = r;
            px[i * 4 + 3] = 255;
        }
    }
    ::ReleaseDC(nullptr, hdc);
    return hbmp;
}

// ──────────────────────────────────────────────────────────────────────
// Test: HBITMAP → cv::Mat pixel values preserved (solid red).
// ──────────────────────────────────────────────────────────────────────
TEST(ImageUtils, HBitmapToMatRedPixels) {
    const int W = 8, H = 8;
    HBITMAP hbmp = createTestBitmap(W, H, RGB(255, 0, 0));
    ASSERT_NE(hbmp, nullptr);

    cv::Mat mat = hbitmapToMat(hbmp);
    ::DeleteObject(hbmp);

    ASSERT_FALSE(mat.empty());
    EXPECT_EQ(mat.cols, W);
    EXPECT_EQ(mat.rows, H);
    EXPECT_EQ(mat.type(), CV_8UC3);

    // All pixels should be BGR(0, 0, 255) = red
    cv::Vec3b pixel = mat.at<cv::Vec3b>(0, 0);
    EXPECT_EQ(pixel[0], 0)   << "Blue channel should be 0 for red";
    EXPECT_EQ(pixel[1], 0)   << "Green channel should be 0 for red";
    EXPECT_EQ(pixel[2], 255) << "Red channel should be 255 for red";
}

// ──────────────────────────────────────────────────────────────────────
// Test: HBITMAP → cv::Mat pixel values preserved (solid blue).
// ──────────────────────────────────────────────────────────────────────
TEST(ImageUtils, HBitmapToMatBluePixels) {
    const int W = 4, H = 4;
    HBITMAP hbmp = createTestBitmap(W, H, RGB(0, 0, 255));
    ASSERT_NE(hbmp, nullptr);

    cv::Mat mat = hbitmapToMat(hbmp);
    ::DeleteObject(hbmp);

    ASSERT_FALSE(mat.empty());
    cv::Vec3b pixel = mat.at<cv::Vec3b>(0, 0);
    EXPECT_EQ(pixel[0], 255) << "Blue channel should be 255 for blue";
    EXPECT_EQ(pixel[1], 0)   << "Green channel should be 0 for blue";
    EXPECT_EQ(pixel[2], 0)   << "Red channel should be 0 for blue";
}

// ──────────────────────────────────────────────────────────────────────
// Test: PNG byte-array round-trip: encode → byteArrayToMat → pixel check.
// ──────────────────────────────────────────────────────────────────────
TEST(ImageUtils, PngRoundTrip) {
    // Create a known cv::Mat (green image)
    cv::Mat original(10, 10, CV_8UC3, cv::Scalar(0, 255, 0));

    // Encode to PNG
    std::vector<BYTE> pngData;
    cv::imencode(".png", original, pngData);
    ASSERT_FALSE(pngData.empty());

    // Decode back
    cv::Mat decoded = byteArrayToMat(pngData);
    ASSERT_FALSE(decoded.empty());
    EXPECT_EQ(decoded.cols, 10);
    EXPECT_EQ(decoded.rows, 10);

    // Check pixel
    cv::Vec3b pixel = decoded.at<cv::Vec3b>(5, 5);
    EXPECT_EQ(pixel[0], 0)   << "Blue should be 0 (green image)";
    EXPECT_EQ(pixel[1], 255) << "Green should be 255 (green image)";
    EXPECT_EQ(pixel[2], 0)   << "Red should be 0 (green image)";
}

// ──────────────────────────────────────────────────────────────────────
// Test: ScopedBitmap RAII - release() transfers ownership.
// ──────────────────────────────────────────────────────────────────────
TEST(ImageUtils, ScopedBitmapRelease) {
    HBITMAP hbmp = createTestBitmap(4, 4, RGB(128, 128, 128));
    ASSERT_NE(hbmp, nullptr);

    HBITMAP released;
    {
        ScopedBitmap scoped(hbmp);
        EXPECT_TRUE(static_cast<bool>(scoped));
        released = scoped.release();
        EXPECT_FALSE(static_cast<bool>(scoped));
    }
    // released should still be valid (not deleted by scoped)
    EXPECT_NE(released, nullptr);
    ::DeleteObject(released);  // Must clean up manually after release()
}

// ──────────────────────────────────────────────────────────────────────
// Test: ScopedBitmap RAII - move constructor.
// ──────────────────────────────────────────────────────────────────────
TEST(ImageUtils, ScopedBitmapMove) {
    HBITMAP hbmp = createTestBitmap(4, 4, RGB(64, 64, 64));
    ASSERT_NE(hbmp, nullptr);

    ScopedBitmap a(hbmp);
    ScopedBitmap b(std::move(a));
    EXPECT_FALSE(static_cast<bool>(a));
    EXPECT_TRUE(static_cast<bool>(b));
    EXPECT_EQ(b.get(), hbmp);
    // b's destructor will call DeleteObject
}

#endif // KAIWA_HAS_PADDLEOCR
