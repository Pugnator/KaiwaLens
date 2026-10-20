/// @file screen_stream_x11.cc
/// @brief Screen stream on Linux: a stand-in until LNX-X04 and LNX-W04 (spec 067, tasks T041 and T043).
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
