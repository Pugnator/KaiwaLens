/// @file unavailable_capture.cc
/// @brief Reading the screen on Linux, until it exists (spec 026 T028):
/// an empty Image with the reason, never a blank one presented as a
/// capture (FR-007). Replaced by x11_capture.cc (T059) and the ScreenCast
/// portal (T073).

#include "kaiwa/platform/capture.hpp"
#include "linux_internal.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "reading the screen on Linux arrives with spec 026 US3 (XShm, T059) and US4 "
                                "(the ScreenCast portal, T073)";
}

namespace ScreenCapture
{
Image grab(const Rect &)
{
    return {};
}

std::string lastError()
{
    return kReason;
}

ServiceState state()
{
    return ServiceState::Unavailable;
}
} // namespace ScreenCapture

ServiceChoice Linux::captureChoice()
{
    return {"ScreenCapture", "none", ScreenCapture::state(), kReason};
}

} // namespace Kaiwa::Platform
