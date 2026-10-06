/// @file fatal.hh
/// @brief An error nothing else handled ends the program with an
/// explanation, never a bare crash (owner, 2026-09-28: "crash is not an
/// option for a user").
///
/// Such an error cannot be recovered from where it surfaces: an exception
/// that reached main(), or one that left a background thread, which ends
/// the process through std::terminate. What can be done is done: it is
/// logged and the log flushed, a crash dump is written where the system
/// has one, the learner is told in the program's own words what happened
/// and where the log is, and the program exits.
#pragma once

#include <cstdint>
#include <exception>
#include <functional>
#include <string>

namespace Kaiwa::Platform::Fatal
{

/// Tells the learner; @p detail is the error in words.
using Tell = std::function<void(const std::string &detail)>;

/// From here on, std::terminate - an exception out of a thread, or out of
/// a noexcept function - takes the path above. @p dump writes a crash dump
/// (Kaiwa::Platform::CrashDump::writeNow), when the program has one.
void install(Tell tell, std::function<void()> dump = {});

/// main()'s own work: its exit code, or 1 after the path above when an
/// exception reached it.
int32_t guard(const std::function<int32_t()> &body) noexcept;

/// @p error in words: its what(), or what kind of error it was.
std::string describe(const std::exception_ptr &error);

} // namespace Kaiwa::Platform::Fatal
