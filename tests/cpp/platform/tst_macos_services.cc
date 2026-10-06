/**
 * @file tst_macos_services.cc
 * @brief The Mac's services against the real system (spec 028 T039-T042,
 *        spec 032 T031-T034): a copy, the lock notifications, the voices,
 *        the learner's languages.
 *
 * Built and run only on the Mac, by tools/macos_suites.sh. The lock test
 * posts the system's own distributed notifications itself; nothing is
 * locked.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/clipboard.hh"
#include "kaiwa/platform/events.hh"
#include "kaiwa/platform/locale.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/session_lock.hh"
#include "kaiwa/platform/speech.hh"
#include "macos/macos_internal.hh"
#include "posix/posix_internal.hh"

#include <CoreFoundation/CoreFoundation.h>

#include <chrono>
#include <string>
#include <thread>
#include <variant>

using namespace Kaiwa::Platform;

namespace
{
void drain()
{
    Event event;
    while (nextEvent(event))
    {
    }
}

/// Run the main run loop and pump() until an event of type T, or @p ms.
template <typename T> bool arrives(int32_t ms)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < deadline)
    {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, false);
        MacOS::resetClipboardPollForTests();
        pump();
        Event event;
        while (nextEvent(event))
        {
            if (std::holds_alternative<T>(event))
            {
                return true;
            }
        }
    }
    return false;
}
} // namespace

TEST(MacServices, ACopyArrivesAsClipboardChanged)
{
    Clipboard::watch(true);
    ASSERT_EQ(Clipboard::state(), ServiceState::Ready);
    drain();
    // pbcopy is another program copying, as the learner's browser would.
    ASSERT_EQ(std::system("printf 'KaiwaLens test' | pbcopy"), 0); // NOLINT(concurrency-mt-unsafe)
    EXPECT_TRUE(arrives<ClipboardChanged>(2000));
    EXPECT_EQ(Clipboard::text(), "KaiwaLens test");
}

TEST(MacServices, LockNotificationsPostLockEvents)
{
    SessionLock::watch();
    ASSERT_EQ(SessionLock::state(), ServiceState::Ready);
    drain();
    CFNotificationCenterRef center = CFNotificationCenterGetDistributedCenter();
    CFNotificationCenterPostNotification(center, CFSTR("com.apple.screenIsLocked"), nullptr, nullptr, true);
    EXPECT_TRUE(arrives<SessionLocked>(3000));
    CFNotificationCenterPostNotification(center, CFSTR("com.apple.screenIsUnlocked"), nullptr, nullptr, true);
    EXPECT_TRUE(arrives<SessionUnlocked>(3000));
}

TEST(MacServices, JapaneseVoicesAreListedOrTheReasonSaysWhy)
{
    const auto voices = Speech::voices();
    EXPECT_FALSE(voices.empty()) << "every Mac has some voice";
    bool japanese = false;
    for (const auto &voice : voices)
    {
        japanese = japanese || voice.culture.rfind("ja", 0) == 0;
    }
    EXPECT_EQ(Speech::reason(), japanese ? "" : "no-japanese-voice");
}

TEST(MacServices, PreferredLanguagesComeFromTheSystem)
{
    const auto preferred = Posix::systemPreferredLanguages();
    ASSERT_FALSE(preferred.empty()) << "System Settings always has a language";
    EXPECT_EQ(Locale::uiLanguages(), preferred) << "the system's list leads, before LANG";
}
