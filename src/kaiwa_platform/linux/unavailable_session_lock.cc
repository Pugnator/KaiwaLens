/// @file unavailable_session_lock.cc
/// @brief Knowing when the session locks, on Linux, until it exists (spec
/// 026 T028): logged and left alone, as the contract allows - nothing
/// depends on it enough to stop the application. Replaced by
/// session_lock_logind.cc (T085).

#include "kaiwa/platform/session_lock.hpp"
#include "linux_internal.hpp"

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "the session lock (logind LockedHint) arrives with spec 026 US5 (T085)";
}

namespace SessionLock
{
void watch()
{
    LOG_INFO("SessionLock: {}\n", kReason);
}

ServiceState state()
{
    return ServiceState::Unavailable;
}
} // namespace SessionLock

ServiceChoice Linux::sessionLockChoice()
{
    return {"SessionLock", "none", SessionLock::state(), kReason};
}

} // namespace Kaiwa::Platform
