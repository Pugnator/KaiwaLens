#include <cstdint>
/// @file image_utils.cc
/// @brief A screen capture as the recogniser's input.

#ifdef KAIWA_HAS_PADDLEOCR

#include "image_utils.hh"
#include "ocr/ocr_log.hh"
#include "ocr/raster.hh"

#include <cstring>

namespace Kaiwa::OCR
{

cv::Mat imageToMat(const Kaiwa::Platform::Image &image)
{
    if (image.empty())
    {
        LOG_ERROR("imageToMat: empty capture\n");
        return {};
    }

    // Spec 019: a channel drop, not a colour conversion. The capture is
    // BGRA because that is what every platform gives without converting;
    // the models want three channels in the same order.
    const Raster::Image three =
        Raster::toThreeChannel(Raster::ImageView{image.pixels.data(), image.width, image.height, 4, image.stride});
    if (three.empty())
    {
        return {};
    }

    cv::Mat bgr(three.height, three.width, CV_8UC3);
    for (int32_t y = 0; y < three.height; ++y)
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
