/// @file screen_text_replay.hh
/// @brief Replays a video through the screen text cache and reports what it
/// cost and which subtitles it found (spec 067 T038, research T-R5).
#pragma once

#include "ocr/paddleocr_engine.hh"

#include <cstdint>
#include <string>

namespace Kaiwa::Bench
{

struct ReplayOptions
{
    std::string video;    ///< the file ffmpeg reads
    std::string srt;      ///< its cues, or empty for a performance-only run
    int32_t width = 1280; ///< the monitor the video is played on
    int32_t height = 720;
    bool windowed = false; ///< the video in a window in the middle, not full screen
    double seconds = 60.0; ///< how much of it to play
    double startAt = 0.0;  ///< where in it to start
    int32_t frameMs = 100; ///< the cache's frame interval
    /// Read captions that hold still over the moving picture, as decision 004
    /// tried. Off, as in the application (decision 013).
    bool readCaptions = false;
};

/// Plays the video as 1280x720 (by default) frames at 10 a second into the
/// cache, with the engine doing the reads, and prints a report. 0 on success.
int replayScreenText(const ReplayOptions &options, Kaiwa::OCR::PaddleOCREngine &engine);

} // namespace Kaiwa::Bench
