/// @file process.hpp
/// @brief Starting programs, and this one again (spec 026).
#pragma once

#include <string>
#include <vector>

namespace Kaiwa::Platform::Process
{

/// The file this process was started from: the AppImage itself when it
/// runs as one, not the mounted binary inside it.
std::string selfPath();

/// Start @p path with @p args, not waiting for it. False with lastError()
/// when it could not be started.
bool launch(const std::string &path, const std::vector<std::string> &args);

/// Start this program again with @p args (after an update, "Restart now").
bool relaunchSelf(const std::vector<std::string> &args);

/// Open @p target (a URL or a system settings page) with whatever the
/// desktop uses for it.
bool open(const std::string &target);

std::string lastError();

/// End the process now, without running static destructors (the watchdogs
/// that must not wait on a stuck thread).
[[noreturn]] void exitNow(int code);

} // namespace Kaiwa::Platform::Process
