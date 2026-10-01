/// @file session_lock_logind.hh
/// @brief The session lock through logind, with its bus given (spec 032
/// T019): the application watches the system bus, a test a fake logind on
/// a private one.
#pragma once

#include "dbus.hh"

#include <string>

namespace Kaiwa::Platform::Logind
{

/// logind's name and the session interface.
inline constexpr const char *kBusName = "org.freedesktop.login1";
inline constexpr const char *kSessionInterface = "org.freedesktop.login1.Session";

/// Watch the session at @p sessionPath on @p bus: its LockedHint and its
/// Lock/Unlock signals post SessionLocked and SessionUnlocked, once per
/// change. The bus is dispatched by whoever owns it (pump(), or a test).
void watchOn(DBus::Connection &bus, const std::string &sessionPath);

/// Whether the last report was locked (tests).
bool lockedForTests();

/// Forget the watched session and the state (tests).
void resetForTests();

} // namespace Kaiwa::Platform::Logind
