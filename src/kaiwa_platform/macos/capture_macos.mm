/// @file capture_macos.mm
/// @brief Screen capture on macOS, until it exists (spec 028 T011): nothing
/// is grabbed, and the reason says which task brings it. Replaced by
/// ScreenCaptureKit's one-shot screenshot (T032).

#include "kaiwa/platform/capture.hh"
#include "macos_internal.hh"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "screen capture arrives on macOS with spec 028 T032";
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

ServiceChoice MacOS::captureChoice()
{
    return {"ScreenCapture", "none", ScreenCapture::state(), kReason};
}

} // namespace Kaiwa::Platform
