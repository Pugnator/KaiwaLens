/// @file linux_internal.hh
/// @brief What the Linux services tell each other (spec 026).
#pragma once

#include "../posix/posix_internal.hh"
#include "kaiwa/platform/session.hh"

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
ServiceChoice promptChoice();
ServiceChoice locationsChoice();

/// The environment, read as the services shared with macOS read it
/// (posix/posix_internal.hh says why that is safe).
using Posix::environment;

/// The application's ID as init() was given it ("KaiwaLens").
const std::string &appId();

/// The desktop entry the portal knows @p appId by: "org.kaiwalens.<appId>"
/// when a package installed that entry (the .deb), else @p appId (an
/// AppImage's own entry, desktop_entry.cc).
std::string desktopEntryId(const std::string &appId);

/// Answer what the session bus has waiting (the tray's calls): from pump().
void dispatchSessionBus();

/// The X server's release, as XWayland numbers itself: X.Org's release
/// number 1.24.1 is XWayland 24.1 (spec 032 T013). "" without a server.
std::string xServerRelease();

/// Dispatch the system bus, where logind's lock signals arrive (spec 032
/// T019): from pump(), never blocking; nothing until the lock is watched.
void dispatchSystemBus();

/// Drain the clipboard watcher's X events and post ClipboardChanged for a
/// copy (spec 032 T018): from pump(), never blocking.
void pumpClipboard();

} // namespace Kaiwa::Platform::Linux
