/// @file portal_globalshortcuts.hh
/// @brief Global hotkeys on a Wayland session through the GlobalShortcuts
/// portal (spec 026 T075, research R6).
///
/// The portal binds a whole set at once and answers later, after the
/// desktop has shown (or skipped) its dialog; presses arrive as Activated
/// signals. bind() therefore records, and flush() - from Platform::pump() -
/// sends the set once the binds have settled and reads the answer. The
/// desktop decides the keys; the combos from the settings are its
/// suggestion (preferred_trigger).
#pragma once

#include "kaiwa/platform/hotkeys.hh"
#include "kaiwa/platform/session.hh"
#include "dbus.hh"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Kaiwa::Platform::PortalShortcuts
{

/// The portal's id for hotkey @p id: "kaiwa-<id>".
std::string shortcutId(int32_t id);

/// CreateSession on @p bus; false with @p error.
bool createSession(DBus::Connection &bus, std::string &handle, std::string &error);

/// BindShortcuts for @p bindings on @p handle. The Response is expected at
/// @p requestPath; the caller takes it with Portal::tryTakeResponse.
bool requestBind(DBus::Connection &bus, const std::string &handle,
                 const std::vector<std::pair<int32_t, Combo>> &bindings, std::string &requestPath, std::string &error);

/// Watch Activated on @p bus: a press of @p handle's shortcut "kaiwa-<id>"
/// posts HotkeyPressed{id, HotkeySource::Portal}.
void watchActivated(DBus::Connection &bus, const std::string &handle);

/// The Hotkeys service on a Wayland session with the portal.
void start();
bool bind(int32_t id, const Combo &combo);
void unbind(int32_t id);
std::string lastRefusal();
ServiceState state();
void stop();

/// From Platform::pump(): send the settled set, read the portal's answer.
void flush();

} // namespace Kaiwa::Platform::PortalShortcuts
