/// @file session_lock_win32.cc
/// @brief Session lock notifications on Windows, moved from kaiwa_app's
/// main.cc (spec 026 T020).
///
/// One change, on purpose: a refused registration used to make main()
/// return 1 - the application would not start - although the notification
/// is only logged. It is logged now, and the application runs.

#include "kaiwa/platform/session_lock.hpp"
#include "win32_internal.hpp"

#include <wtsapi32.h>

#include "logger/log.hpp"

namespace Kaiwa::Platform::SessionLock
{

namespace
{
bool g_watching = false;
}

void watch()
{
    HWND window = Win32::messageWindow();
    if (window == nullptr || g_watching)
    {
        return;
    }
    g_watching = WTSRegisterSessionNotification(window, NOTIFY_FOR_ALL_SESSIONS) != FALSE;
    if (!g_watching)
    {
        LOG_INFO("Session lock: notifications refused (error {}); running without them\n", GetLastError());
    }
}

ServiceState state()
{
    return g_watching ? ServiceState::Ready : ServiceState::Unavailable;
}

} // namespace Kaiwa::Platform::SessionLock
