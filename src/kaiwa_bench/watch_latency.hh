/// @file watch_latency.hh
/// @brief How long Watch takes to show a subtitle that appeared or changed,
/// and what its settings do to that (owner's question, 2026-10-20).
#pragma once

#include "ocr/paddleocr_engine.hh"

#include <string>

namespace Kaiwa::Bench
{

struct WatchLatencyOptions
{
    std::string video;
    int32_t width = 1280;
    int32_t height = 720;
    double bandTop = 0.70; ///< the subtitle band starts this far down the frame
    double bandLeft = 0.0; ///< and spans these fractions of its width
    double bandRight = 1.0;
    double seconds = 60.0;
    double startAt = 0.0;
    int32_t fps = 20; ///< the resolution of the truth: 50 ms
};

/// Reads the band of every frame with the engine to learn when the caption
/// really changed, then plays Watch's own stability rules over that timeline
/// at several settings and reports the delay before each change is shown.
int measureWatchLatency(const WatchLatencyOptions &options, Kaiwa::OCR::PaddleOCREngine &engine);

} // namespace Kaiwa::Bench
