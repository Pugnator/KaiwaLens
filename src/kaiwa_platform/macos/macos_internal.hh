/// @file macos_internal.hh
/// @brief What the macOS services tell each other (spec 028 T011,
/// contracts/platform-macos.md). Plain C++: nothing outside macos/ sees
/// Objective-C.
#pragma once

#include "kaiwa/platform/session.hh"

#include <string>

namespace Kaiwa::Platform::MacOS
{

/// Each service's file says which implementation it is and how ready, so
/// the start-up log and `--log-session` name what was linked: a stand-in
/// (implementation "none", with the task that replaces it) until then.
ServiceChoice hotkeysChoice();
ServiceChoice captureChoice();
ServiceChoice overlayChoice();
ServiceChoice displayChoice();
ServiceChoice trayChoice();
ServiceChoice clipboardChoice();
ServiceChoice sessionLockChoice();
ServiceChoice speechChoice();
ServiceChoice promptChoice();
ServiceChoice locationsChoice();

/// The application's ID as init() was given it ("KaiwaLens").
const std::string &appId();

/// Compare the pasteboard's change count and post ClipboardChanged for a
/// copy (spec 032 T031): from pump(), on the main thread.
void pumpClipboard();

/// Let the next pumpClipboard() look at once (tests).
void resetClipboardPollForTests();

} // namespace Kaiwa::Platform::MacOS
