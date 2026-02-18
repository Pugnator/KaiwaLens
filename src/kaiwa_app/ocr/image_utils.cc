/// @file image_utils.cc
/// @brief HBITMAP ↔ cv::Mat conversion implementation.

#ifdef KAIWA_HAS_PADDLEOCR

#include "image_utils.hpp"
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include "ocr/ocr_log.hpp"

namespace Kaiwa::OCR
{

    cv::Mat hbitmapToMat(HBITMAP hBitmap)
    {
        if (!hBitmap)
        {
            LOG_ERROR("hbitmapToMat: null HBITMAP\n");
            return {};
        }

        BITMAP bm{};
        if (!::GetObject(hBitmap, sizeof(BITMAP), &bm))
        {
            LOG_ERROR("hbitmapToMat: GetObject failed\n");
            return {};
        }

        BITMAPINFOHEADER bi{};
        bi.biSize = sizeof(bi);
        bi.biWidth = bm.bmWidth;
        bi.biHeight = -bm.bmHeight; // top-down DIB
        bi.biPlanes = 1;
        bi.biBitCount = 32; // BGRA
        bi.biCompression = BI_RGB;

        cv::Mat bgra(bm.bmHeight, bm.bmWidth, CV_8UC4);

        HDC hdc = ::GetDC(nullptr);
        if (!hdc)
        {
            LOG_ERROR("hbitmapToMat: GetDC failed\n");
            return {};
        }

        int lines = ::GetDIBits(hdc, hBitmap, 0, bm.bmHeight,
                                bgra.data,
                                reinterpret_cast<BITMAPINFO *>(&bi),
                                DIB_RGB_COLORS);
        ::ReleaseDC(nullptr, hdc);

        if (lines == 0)
        {
            LOG_ERROR("hbitmapToMat: GetDIBits returned 0 lines\n");
            return {};
        }

        cv::Mat bgr;
        cv::cvtColor(bgra, bgr, cv::COLOR_BGRA2BGR);
        return bgr;
    }

    cv::Mat byteArrayToMat(const std::vector<BYTE> &pngData)
    {
        if (pngData.empty())
        {
            LOG_ERROR("byteArrayToMat: empty input\n");
            return {};
        }

        cv::Mat buf(1, static_cast<int>(pngData.size()), CV_8UC1,
                    const_cast<BYTE *>(pngData.data()));
        cv::Mat img = cv::imdecode(buf, cv::IMREAD_COLOR);
        if (img.empty())
        {
            LOG_ERROR("byteArrayToMat: cv::imdecode failed\n");
        }
        return img;
    }

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
