#pragma once
/// @file image_utils.hpp
/// @brief A screen capture as the recogniser's input (spec 026 T015).
///
/// The capture itself is the platform's (Kaiwa::Platform::ScreenCapture):
/// GDI on Windows, XShm or a portal stream on Linux. What arrives is BGRA;
/// the models want three channels in the same order.

#ifdef KAIWA_HAS_PADDLEOCR

#include "kaiwa/platform/capture.hpp"

#include <opencv2/core.hpp>

namespace Kaiwa::OCR
{

/// The capture as cv::Mat, BGR, CV_8UC3: a channel drop, not a colour
/// conversion. Empty for an empty capture.
cv::Mat imageToMat(const Kaiwa::Platform::Image &image);

// byteArrayToMat was removed in spec 019: nothing in the application
// called it, and it was the only PNG decode. If a byte array ever needs
// decoding again, that is the moment to choose a codec - not before.

// hbitmapToMat and ScopedBitmap went in spec 026: the HBITMAP never leaves
// the platform now, which reads it straight into the Image.

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
