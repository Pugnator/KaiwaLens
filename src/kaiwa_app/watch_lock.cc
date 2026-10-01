/// @file watch_lock.cc
/// @brief Watch and the locked session (spec 032 T020, FR-008): Watch stops
/// capturing while the screen is locked and looks again at once when it is
/// unlocked, on every system. Apart from watch_window.cc so the interface
/// tests, which do not build Watch's capture, can hold it.

#include "kaiwa_app.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"

namespace
{
/// Set by the event loop, read by Watch's tick: both on the main thread.
bool g_paused = false;
bool g_lookNow = false;
} // namespace

void onSessionLock(bool locked)
{
    RECORD_CALL();
    if (locked == g_paused)
    {
        return;
    }
    g_paused = locked;
    g_lookNow = !locked; // the line may have changed while locked
    const bool watching = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch;
    LOG_INFO("Session: {}{}\n", locked ? "locked" : "unlocked",
             watching ? (locked ? ", Watch paused" : ", Watch resumed") : "");
}

bool watchPausedForLock()
{
    return g_paused;
}

bool takeWatchLookNow()
{
    RECORD_CALL();
    const bool now = g_lookNow;
    g_lookNow = false;
    return now;
}
