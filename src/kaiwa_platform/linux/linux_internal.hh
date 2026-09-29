/// @file linux_internal.hh
/// @brief What the Linux services tell each other (spec 026).
#pragma once

#include "kaiwa/platform/session.hh"

#include <cstdlib>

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

/// std::getenv, in the one place that says why it is safe here: nothing in
/// the program writes its environment (no setenv, putenv or unsetenv), so
/// a read cannot race a writer however many threads read.
inline const char *environment(const char *name)
{
    return std::getenv(name); // NOLINT(concurrency-mt-unsafe) never written, see above
}

/// The application's ID as init() was given it ("KaiwaLens").
const std::string &appId();

/// The desktop entry the portal knows @p appId by: "org.kaiwalens.<appId>"
/// when a package installed that entry (the .deb), else @p appId (an
/// AppImage's own entry, desktop_entry.cc).
std::string desktopEntryId(const std::string &appId);

/// Answer what the session bus has waiting (the tray's calls): from pump().
void dispatchSessionBus();

} // namespace Kaiwa::Platform::Linux
