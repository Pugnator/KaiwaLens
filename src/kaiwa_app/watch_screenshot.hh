/// @file watch_screenshot.hh
/// @brief Debug captures with the source readings composited (spec 055).
#pragma once
#include "kaiwa/platform/capture.hh"
#include <filesystem>

namespace KaiwaUI::WatchScreenshot
{
/// Bounds containing the watched rectangle and the optional rendered overlay.
Kaiwa::Platform::Rect bounds(const Kaiwa::Platform::Rect &region, const Kaiwa::Platform::Image &overlay);
/// Overlay is top-down BGRA with premultiplied alpha; desktop positions and scale are honoured.
void composite(Kaiwa::Platform::Image &background, const Kaiwa::Platform::Image &overlay);
bool writePng(const std::filesystem::path &file, const Kaiwa::Platform::Image &image);
} // namespace KaiwaUI::WatchScreenshot
