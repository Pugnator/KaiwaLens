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
/// when it could not be started. On Windows the arguments are appended to
/// the quoted path as written - an installer's `/LOG="..."` arrives exactly
/// so; elsewhere each is one argument.
bool launch(const std::string &path, const std::vector<std::string> &args);

/// Start this program again with @p args, in its own folder ("Restart now").
bool relaunchSelf(const std::vector<std::string> &args);

/// Another of our programs, found where this system keeps it (spec 026
/// T065): @p binary ("kotoba_app") beside this one on Windows and in a build
/// tree; for a Linux package, @p package's AppImage ("KotobaBattle") beside
/// this one's, then in ~/Applications. "" when not found; every place
/// looked in is added to @p looked, for telling the learner.
std::string findProgram(const std::string &binary, const std::string &package, std::vector<std::string> &looked);

/// Why the last launch failed: the system's error code on Windows (shown
/// to the learner as a detail), its message elsewhere.
std::string lastError();

/// End the process now, without running static destructors (the watchdogs
/// that must not wait on a stuck thread).
[[noreturn]] void exitNow(int code);

} // namespace Kaiwa::Platform::Process
