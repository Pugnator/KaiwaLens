/// @file hearing_unsupported.cc
/// @brief Hearing on the systems where it is measured but not built yet
/// (spec 065, owner decision D6: macOS first). It says so; it never pretends,
/// and never falls back to the whole machine's sound.

#include "kaiwa/platform/hearing.hh"

namespace Kaiwa::Platform::Hearing
{

Source sourceAt(const Rect &)
{
    return {};
}

bool start(const Source &, Sink)
{
    return false;
}

void stop()
{
}

bool hearing()
{
    return false;
}

ServiceState state()
{
    return ServiceState::Unavailable;
}

std::string lastError()
{
    return "hearing.unsupported";
}

bool permitted()
{
    return false;
}

void askPermission()
{
}

} // namespace Kaiwa::Platform::Hearing
