#include <cstdint>
/// @file image_utils.cc
/// @brief A screen capture as the recogniser's input.

#ifdef KAIWA_HAS_PADDLEOCR

#include "image_utils.hh"
#include "ocr/ocr_log.hh"
#include "ocr/raster.hh"

namespace Kaiwa::OCR
{

Raster::Image captureToImage(const Kaiwa::Platform::Image &image)
{
    if (image.empty())
    {
        LOG_ERROR("captureToImage: empty capture\n");
        return {};
    }

    // Spec 019: a channel drop, not a colour conversion. The capture is
    // BGRA because that is what every platform gives without converting;
    // the models want three channels in the same order.
    return Raster::toThreeChannel(Raster::ImageView{image.pixels.data(), image.width, image.height, 4, image.stride});
}

// byteArrayToMat is gone (spec 019). It decoded a PNG and had no caller in
// the application - only a round-trip test that existed to exercise it,
// which went with it. The application reads its images off the screen, never
// from a file; the tests' and the bench's PNGs are read by ocr/png_read.hh.

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
