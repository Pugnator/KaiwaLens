#pragma once
/// @file image_utils.hpp
/// @brief HBITMAP ↔ cv::Mat conversion utilities for Windows screen capture.

#ifdef KAIWA_HAS_PADDLEOCR

#include <vector>
#include <windows.h>
#include <opencv2/core.hpp>

namespace Kaiwa::OCR
{

    /// Convert a Windows HBITMAP to cv::Mat (BGR, CV_8UC3).
    /// The caller retains ownership of hBitmap — no DeleteObject is called.
    cv::Mat hbitmapToMat(HBITMAP hBitmap);

    /// Decode PNG byte array to cv::Mat (BGR, CV_8UC3).
    cv::Mat byteArrayToMat(const std::vector<BYTE> &pngData);

    /// RAII wrapper for HBITMAP that calls DeleteObject on destruction.
    class ScopedBitmap
    {
    public:
        explicit ScopedBitmap(HBITMAP bmp = nullptr) : bmp_(bmp) {}
        ~ScopedBitmap()
        {
            if (bmp_)
                ::DeleteObject(bmp_);
        }

        ScopedBitmap(const ScopedBitmap &) = delete;
        ScopedBitmap &operator=(const ScopedBitmap &) = delete;
        ScopedBitmap(ScopedBitmap &&o) noexcept : bmp_(o.bmp_) { o.bmp_ = nullptr; }
        ScopedBitmap &operator=(ScopedBitmap &&o) noexcept
        {
            if (this != &o)
            {
                if (bmp_)
                    ::DeleteObject(bmp_);
                bmp_ = o.bmp_;
                o.bmp_ = nullptr;
            }
            return *this;
        }

        HBITMAP get() const { return bmp_; }
        HBITMAP release()
        {
            auto h = bmp_;
            bmp_ = nullptr;
            return h;
        }
        explicit operator bool() const { return bmp_ != nullptr; }

    private:
        HBITMAP bmp_;
    };

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
