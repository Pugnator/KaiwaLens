#pragma once
/// @file png_read.hh
/// @brief A PNG file as the recogniser's input, for the tests and the bench
/// (spec 019).
///
/// The application never reads a PNG: its images come off the screen. The
/// tests and kaiwa_bench read their fixtures from files, and cv::imread did
/// that until OpenCV went. This is what replaced it, written for those files
/// and no others: 8-bit grey, grey and alpha, RGB and RGBA, not interlaced.
/// Anything else is refused with a reason rather than decoded wrongly.
/// zlib inflates; nothing else is needed, and zlib already ships.

#include "raster.hh"

#include <string>

namespace Kaiwa::OCR
{

/// The PNG at @p path (UTF-8) as three-channel BGR, as `cv::imread` with
/// IMREAD_COLOR gave it: alpha dropped, not blended, and no gamma applied.
/// Empty when it cannot be read; @p why, when given, says why.
Raster::Image readPngAsBgr(const std::string &path, std::string *why = nullptr);

} // namespace Kaiwa::OCR
