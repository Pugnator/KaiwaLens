#pragma once
#include "ocr/raster.hh"
#include "kaiwa/platform/capture.hh"
#include <vector>
namespace KaiwaUI::Watch
{
/// Mean absolute byte difference; unchanged frames bypass recognition.
bool frameChanged(const Kaiwa::OCR::Raster::Image &frame, const Kaiwa::OCR::Raster::Image &previous, double threshold,
                  const std::vector<Kaiwa::Platform::Rect> &textAreas = {});
/// Reader-thread state. Keep detected spans through gaps so sparse text can
/// reappear below the whole-frame threshold; discard them on region re-arm.
class FrameMemory
{
  public:
    bool needsRecognition(const Kaiwa::OCR::Raster::Image &frame, std::uint32_t session,
                          const std::vector<Kaiwa::Platform::Rect> &textAreas, bool confirm, double threshold);

  private:
    Kaiwa::OCR::Raster::Image previous_;
    std::vector<Kaiwa::Platform::Rect> textAreas_;
    std::uint32_t session_ = 0;
};
} // namespace KaiwaUI::Watch
