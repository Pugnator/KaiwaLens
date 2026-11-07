#pragma once
#include "ocr/raster.hh"
#include "kaiwa/platform/capture.hh"
#include <vector>
#include <chrono>
namespace KaiwaUI::Watch
{
/// Local mean absolute byte difference, including areas not previously read.
bool frameChanged(const Kaiwa::OCR::Raster::Image &frame, const Kaiwa::OCR::Raster::Image &previous, double threshold,
                  const std::vector<Kaiwa::Platform::Rect> &textAreas = {});
/// Reader-thread state. Keep detected spans through gaps so sparse text can
/// reappear below the whole-frame threshold; discard them on region re-arm.
class FrameMemory
{
  public:
    using Clock = std::chrono::steady_clock;
    /// Retry even sub-threshold changes after this long [H]; ordinary text
    /// changes are discovered immediately by the tile comparison.
    static constexpr auto discoveryInterval = std::chrono::seconds(2);
    bool needsRecognition(const Kaiwa::OCR::Raster::Image &frame, std::uint32_t session,
                          const std::vector<Kaiwa::Platform::Rect> &textAreas, bool confirm, double threshold,
                          Clock::time_point now = Clock::now());

  private:
    Kaiwa::OCR::Raster::Image previous_;
    std::vector<Kaiwa::Platform::Rect> textAreas_;
    std::uint32_t session_ = 0;
    Clock::time_point lastRead_{};
};
} // namespace KaiwaUI::Watch
