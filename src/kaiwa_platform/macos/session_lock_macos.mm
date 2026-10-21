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
bool g_locked = false;   ///< what has been reported
bool g_screenLock = false; ///< the lock notifications say locked
bool g_saver = false;      ///< the screen saver is running
id g_lockObserver = nil;
id g_unlockObserver = nil;
id g_saverStartObserver = nil;
id g_saverStopObserver = nil;

/// The screen is out of reach while it is locked or the screen saver runs
/// (spec 067 FR-015, MAC-09). A Mac that asks for a password sends both; one
/// that does not sends only the screen saver pair.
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

void update()
{
    report(g_screenLock || g_saver);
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
                                       g_screenLock = true;
                                       update();
                                     }];
    g_unlockObserver = [center addObserverForName:@"com.apple.screenIsUnlocked"
                                           object:nil
                                            queue:[NSOperationQueue mainQueue]
                                       usingBlock:^(NSNotification *) {
                                         g_screenLock = false;
                                         update();
                                       }];
    // Seen without a permission (findings-macos.md, MAC-04).
    g_saverStartObserver = [center addObserverForName:@"com.apple.screensaver.didstart"
                                               object:nil
                                                queue:[NSOperationQueue mainQueue]
                                           usingBlock:^(NSNotification *) {
                                             g_saver = true;
                                             update();
                                           }];
    g_saverStopObserver = [center addObserverForName:@"com.apple.screensaver.didstop"
                                              object:nil
                                               queue:[NSOperationQueue mainQueue]
                                          usingBlock:^(NSNotification *) {
                                            g_saver = false;
                                            update();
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
            g_watching ? "com.apple.screenIsLocked/Unlocked, screensaver.didstart/didstop" : "not watching"};
}

} // namespace Kaiwa::Platform
