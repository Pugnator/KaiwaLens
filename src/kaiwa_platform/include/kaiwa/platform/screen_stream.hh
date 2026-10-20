/// @file screen_stream.hh
/// @brief The screen as a stream of changes (spec 067, contracts/screen-stream.md).
#pragma once

#include "kaiwa/platform/capture.hh"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

namespace ScreenStream
{

struct Point
{
    int32_t x = 0;
    int32_t y = 0;
};

/// Pixels that moved as a block: Windows reports them, nothing else does.
struct Move
{
    Rect source;
    int32_t dx = 0;
    int32_t dy = 0;
};

struct Frame
{
    Image image; ///< the whole monitor, BGRA
    uint64_t sequence = 0;
    std::optional<std::vector<Rect>> damage; ///< nullopt: the system gave no report
    std::vector<Move> moves;                 ///< Windows only
    std::optional<Point> pointer;            ///< when the stream knows it
};

/// Starts streaming the monitor that contains @p point, or switches to it.
/// False with lastError() when the system refuses (permission, a monitor not
/// shared on Wayland). Never prompts by itself: askPermission() does.
bool follow(Point point);

/// The newest frame after @p after, or nullopt when nothing changed. Never
/// blocks longer than @p wait. The damage of skipped frames is merged (G2).
std::optional<Frame> next(uint64_t after, std::chrono::milliseconds wait);

/// Releases everything that held screen pixels (G6).
void stop();

ServiceState state();

/// Why follow() or next() failed, in the learner's words.
std::string lastError();

bool permitted();
void askPermission();

/// Monitors a stream can follow without a new prompt: on Wayland the ones
/// the learner shared, elsewhere all of them.
std::vector<Rect> followableMonitors();

} // namespace ScreenStream

} // namespace Kaiwa::Platform
