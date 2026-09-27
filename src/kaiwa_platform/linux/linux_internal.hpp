/// @file linux_internal.hpp
/// @brief What the Linux services tell each other (spec 026).
#pragma once

#include "kaiwa/platform/session.hpp"

namespace Kaiwa::Platform::Linux
{

/// Each service's file says which implementation it is and how ready, so
/// the start-up log and `--log-session` name what was linked: a stand-in
/// (implementation "none", with the story that replaces it) until then.
ServiceChoice hotkeysChoice();
ServiceChoice captureChoice();
ServiceChoice overlayChoice();
ServiceChoice displayChoice();
ServiceChoice trayChoice();
ServiceChoice clipboardChoice();
ServiceChoice sessionLockChoice();
ServiceChoice speechChoice();
ServiceChoice instanceChoice();
ServiceChoice processChoice();
ServiceChoice promptChoice();
ServiceChoice locationsChoice();

/// The application's ID as init() was given it ("KaiwaLens").
const std::string &appId();

/// Answer what the session bus has waiting (the tray's calls): from pump().
void dispatchSessionBus();

} // namespace Kaiwa::Platform::Linux
