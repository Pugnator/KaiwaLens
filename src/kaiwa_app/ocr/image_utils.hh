#pragma once
/// @file image_utils.hh
/// @brief A screen capture as the recogniser's input (spec 026 T015).
///
/// The capture itself is the platform's (Kaiwa::Platform::ScreenCapture):
/// GDI on Windows, XShm or a portal stream on Linux. What arrives is BGRA;
/// the models want three channels in the same order.

#ifdef KAIWA_HAS_PADDLEOCR

#include "kaiwa/platform/capture.hh"

#include "ocr/raster.hh"

namespace Kaiwa::OCR
{

/// The capture as three-channel BGR: a channel drop, not a colour
/// conversion. Empty for an empty capture.
Raster::Image captureToImage(const Kaiwa::Platform::Image &image);

// byteArrayToMat was removed in spec 019: nothing in the application
// called it, and it was the only PNG decode. If a byte array ever needs
// decoding again, that is the moment to choose a codec - not before.

// hbitmapToMat and ScopedBitmap went in spec 026: the HBITMAP never leaves
// the platform now, which reads it straight into the Image.

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
