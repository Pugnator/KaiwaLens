/// @file image_utils.cc
/// @brief HBITMAP ↔ cv::Mat conversion implementation.

#ifdef KAIWA_HAS_PADDLEOCR

#include "image_utils.hpp"
#include "ocr/ocr_log.hpp"
#include "ocr/raster.hpp"

#include <cstring>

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

    int lines =
        ::GetDIBits(hdc, hBitmap, 0, bm.bmHeight, bgra.data, reinterpret_cast<BITMAPINFO *>(&bi), DIB_RGB_COLORS);
    ::ReleaseDC(nullptr, hdc);

    if (lines == 0)
    {
        LOG_ERROR("hbitmapToMat: GetDIBits returned 0 lines\n");
        return {};
    }

    // Spec 019: a channel drop, not a colour conversion. The capture is
    // BGRA because that is what GetDIBits was asked for; the models want
    // three channels in the same order.
    const Raster::Image three =
        Raster::toThreeChannel(Raster::ImageView{bgra.data, bgra.cols, bgra.rows, 4, static_cast<int>(bgra.step)});
    if (three.empty())
    {
        return {};
    }

    cv::Mat bgr(three.height, three.width, CV_8UC3);
    for (int y = 0; y < three.height; ++y)
    {
        std::memcpy(bgr.ptr<uint8_t>(y), three.row(y), static_cast<std::size_t>(three.width) * 3);
    }
    return bgr;
}

// byteArrayToMat is gone (spec 019). It decoded a PNG into a Mat and had
// no caller in the application - only a round-trip test that existed to
// exercise it, which went with it. It was the only cv::imdecode in the
// project, so removing it also removes most of what made "which PNG
// library do we adopt?" a question. The remaining half is one cv::imencode
// in the HTTP engine; see the spec.

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
