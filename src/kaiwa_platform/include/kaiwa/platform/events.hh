/// @file events.hh
/// @brief What the operating system tells the application, as values
/// (spec 026, data-model.md "Event").
///
/// Producers run on any thread - the hotkey thread, a D-Bus dispatch, the
/// Windows message pump - and post here. The main (render) thread drains
/// the queue once per frame with nextEvent(), which is where the Windows
/// message loop and the WM_KAIWA_* thread messages used to deliver.
#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace Kaiwa::Platform
{

/// Where a hotkey press came from: logged with it (constitution II), so a
/// capture that happened is traceable to the key, the portal or the command
/// that asked for it.
enum class HotkeySource
{
    Win32,  ///< RegisterHotKey
    Grab,   ///< XGrabKey on an X11 session
    Portal, ///< the desktop's GlobalShortcuts portal
    Carbon, ///< macOS's RegisterEventHotKey (spec 028)
    Command ///< the command channel: `kaiwa_app --capture`
};

/// How ready a service is (data-model.md "ServiceChoice").
enum class ServiceState
{
    Ready,
    WaitingPermission, ///< the desktop is asking the learner
    Refused,           ///< the learner or the desktop said no
    Unavailable        ///< the system offers nothing to do it with
};

struct HotkeyPressed
{
    int32_t id = 0;
    HotkeySource source = HotkeySource::Win32;
};

struct TrayCommand
{
    int32_t item = 0; ///< the TrayMenu item id
};

struct ClipboardChanged
{
};

struct SessionLocked
{
};

struct SessionUnlocked
{
};

/// A line from the command channel (contracts/command-channel.md):
/// `capture`, `menu`, `activate`, `quit`.
struct InstanceCommand
{
    std::string command;
    std::vector<std::string> args;
};

struct ServiceStateChanged
{
    std::string service; ///< "Hotkeys", "ScreenCapture", ...
    ServiceState state = ServiceState::Unavailable;
    std::string reason; ///< the system's own words, logged verbatim
};

struct QuitRequested
{
};

using Event = std::variant<HotkeyPressed, TrayCommand, ClipboardChanged, SessionLocked, SessionUnlocked,
                           InstanceCommand, ServiceStateChanged, QuitRequested>;

/// Queue @p event from any thread.
void post(Event event);

/// The oldest event, on the main thread; false when there is none.
bool nextEvent(Event &out);

/// Events waiting (for tests and the frame's log line).
std::size_t pendingEvents();

/// Drop everything waiting (tests; shutdown).
void clearEvents();

} // namespace Kaiwa::Platform
