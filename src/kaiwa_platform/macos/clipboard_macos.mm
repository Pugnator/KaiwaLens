/// @file clipboard_macos.mm
/// @brief The clipboard on macOS: noticing a copy (spec 028 T039, research
/// R15; spec 032 T031).
///
/// macOS has no notification for a copy. The general pasteboard's
/// changeCount goes up with every one, so pump() compares it, at most every
/// 250 ms [H], and posts ClipboardChanged when it moved - as Windows' listener
/// does, KaiwaLens's own copies included. The text is read on demand as
/// NSPasteboardTypeString. A pasteboard privacy prompt on macOS 27, if one
/// appears, is noted by the owner's check (spec 028 T044).

#include "kaiwa/platform/clipboard.hh"
#include "macos_internal.hh"
#include "macos_strings.hh"

#import <AppKit/AppKit.h>

#include "logger/log.hpp"

#include <chrono>
#include <string>

namespace Kaiwa::Platform
{

namespace
{
/// Read and written on the main thread only (watch, pump).
bool g_watching = false;
NSInteger g_lastCount = 0;
// A time_point's default constructor sets zero and cannot throw.
// NOLINTNEXTLINE(bugprone-throwing-static-initialization)
std::chrono::steady_clock::time_point g_lastPoll;
constexpr auto kPollEvery = std::chrono::milliseconds(250); // [H] a copy is noticed within a quarter second
} // namespace

namespace Clipboard
{
void watch(bool on)
{
    if (on == g_watching)
    {
        return;
    }
    g_watching = on;
    if (on)
    {
        g_lastCount = [NSPasteboard generalPasteboard].changeCount;
        LOG_INFO("Clipboard: watching the pasteboard's change count\n");
    }
}

std::string text()
{
    @autoreleasepool
    {
        NSString *value = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
        return MacOS::fromNSString(value);
    }
}

ServiceState state()
{
    return g_watching ? ServiceState::Ready : ServiceState::Unavailable;
}
} // namespace Clipboard

void MacOS::pumpClipboard()
{
    if (!g_watching)
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - g_lastPoll < kPollEvery)
    {
        return;
    }
    g_lastPoll = now;
    const NSInteger count = [NSPasteboard generalPasteboard].changeCount;
    if (count != g_lastCount)
    {
        g_lastCount = count;
        post(ClipboardChanged{});
    }
}

void MacOS::resetClipboardPollForTests()
{
    g_lastPoll = {};
}

ServiceChoice MacOS::clipboardChoice()
{
    return {"Clipboard", "nspasteboard-changecount", Clipboard::state(),
            g_watching ? "polling the general pasteboard" : "not watching"};
}

} // namespace Kaiwa::Platform
