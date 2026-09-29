/// @file session_lock_macos.mm
/// @brief The screen lock on macOS, until it is watched (spec 028 T011):
/// KaiwaLens does not pause when the screen locks. Replaced by the
/// distributed lock notifications (T040).

#include "kaiwa/platform/session_lock.hh"
#include "macos_internal.hh"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "watching the screen lock arrives on macOS with spec 028 T040";
}

namespace SessionLock
{
void watch()
{
}

ServiceState state()
{
    return ServiceState::Unavailable;
}
} // namespace SessionLock

ServiceChoice MacOS::sessionLockChoice()
{
    return {"SessionLock", "none", SessionLock::state(), kReason};
}

} // namespace Kaiwa::Platform
