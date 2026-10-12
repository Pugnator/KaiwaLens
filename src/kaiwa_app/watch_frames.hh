#pragma once
#include "ocr/raster.hh"
#include "kaiwa/platform/capture.hh"
#include <vector>
namespace KaiwaUI::Watch
{
/// Mean absolute byte difference; unchanged frames bypass recognition.
bool frameChanged(const Kaiwa::OCR::Raster::Image &frame, const Kaiwa::OCR::Raster::Image &previous, double threshold,
                  const std::vector<Kaiwa::Platform::Rect> &textAreas = {});
} // namespace KaiwaUI::Watch
