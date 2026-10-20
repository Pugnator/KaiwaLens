/// @file screen_stream_macos.mm
/// @brief Screen stream on macOS: a stand-in until MAC-05 (spec 067, task T039).
/// Says Unavailable and never pretends to stream.

#include "kaiwa/platform/screen_stream.hh"

namespace Kaiwa::Platform::ScreenStream
{

bool follow(Point)
{
    return false;
}

std::optional<Frame> next(uint64_t, std::chrono::milliseconds)
{
    return std::nullopt;
}

void stop()
{
}

ServiceState state()
{
    return ServiceState::Unavailable;
}

std::string lastError()
{
    return "The screen stream is not built on this system yet.";
}

bool permitted()
{
    return false;
}

void askPermission()
{
}

std::vector<Rect> followableMonitors()
{
    return {};
}

} // namespace Kaiwa::Platform::ScreenStream
