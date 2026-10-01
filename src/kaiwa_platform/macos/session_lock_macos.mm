/// @file session_lock_macos.mm
/// @brief The screen lock on macOS (spec 028 T040, research R15; spec 032
/// T032).
///
/// The system announces a lock and an unlock as distributed notifications,
/// com.apple.screenIsLocked and com.apple.screenIsUnlocked, delivered on
/// the main queue while GLFW drains the run loop. Each posts SessionLocked
/// or SessionUnlocked once per change, as Windows' session notifications do;
/// Watch then pauses (spec 032 T020).

#include "kaiwa/platform/session_lock.hh"
#include "macos_internal.hh"

#import <Foundation/Foundation.h>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
/// Main thread only.
bool g_watching = false;
bool g_locked = false;
id g_lockObserver = nil;
id g_unlockObserver = nil;

void report(bool locked)
{
    if (locked == g_locked)
    {
        return;
    }
    g_locked = locked;
    LOG_INFO("SessionLock: the screen {}\n", locked ? "locked" : "unlocked");
    if (locked)
    {
        post(SessionLocked{});
    }
    else
    {
        post(SessionUnlocked{});
    }
}
} // namespace

namespace SessionLock
{
void watch()
{
    if (g_watching)
    {
        return;
    }
    NSDistributedNotificationCenter *center = [NSDistributedNotificationCenter defaultCenter];
    g_lockObserver = [center addObserverForName:@"com.apple.screenIsLocked"
                                         object:nil
                                          queue:[NSOperationQueue mainQueue]
                                     usingBlock:^(NSNotification *) {
                                       report(true);
                                     }];
    g_unlockObserver = [center addObserverForName:@"com.apple.screenIsUnlocked"
                                           object:nil
                                            queue:[NSOperationQueue mainQueue]
                                       usingBlock:^(NSNotification *) {
                                         report(false);
                                       }];
    g_watching = true;
    LOG_INFO("SessionLock: watching the screen lock notifications\n");
}

ServiceState state()
{
    return g_watching ? ServiceState::Ready : ServiceState::Unavailable;
}
} // namespace SessionLock

ServiceChoice MacOS::sessionLockChoice()
{
    return {"SessionLock", "distributed-notifications", SessionLock::state(),
            g_watching ? "com.apple.screenIsLocked/Unlocked" : "not watching"};
}

} // namespace Kaiwa::Platform
