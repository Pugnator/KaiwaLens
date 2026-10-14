/// @file hearing.hh
/// @brief Hearing one application (spec 065, contracts/hearing-service.md):
/// the sound a watched application plays, as mono 16-bit samples, for the
/// speech helper to write subtitles from.
///
/// Only one application's sound is ever taken, never the whole machine's:
/// the same rule as the screen capture's, which takes a window or a region
/// by identity and nothing it was not pointed at. A system that cannot hear
/// one application alone says so (hearing.unsupported); it does not fall
/// back to everything. Started only when Watch starts, by the learner's
/// hotkey.
#pragma once

#include "kaiwa/platform/capture.hh"
#include "kaiwa/platform/events.hh"

#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace Kaiwa::Platform::Hearing
{

/// The application to hear.
struct Source
{
    std::uint64_t process = 0; ///< process id; 0 when none was found
    std::string name;          ///< the application's name, for messages
};

/// The application, other than this one, whose window lies under the
/// centre of @p region. Used only to find an identity: the sound is then
/// taken from that application, not from the screen.
[[nodiscard]] Source sourceAt(const Rect &region);

/// Samples arrive here on the service's own thread: mono, 16-bit, @p rate Hz.
using Sink = std::function<void(std::span<const std::int16_t> samples, int rate)>;

/// Start hearing @p source. False with lastError() when it was refused or the
/// system cannot do it.
[[nodiscard]] bool start(const Source &source, Sink sink);

/// Stop, and wait until no more samples will arrive.
void stop();

[[nodiscard]] bool hearing();

[[nodiscard]] ServiceState state();

/// Why the last start failed, as a message key: hearing.no_application,
/// hearing.permission, hearing.unsupported or hearing.failed. The system's
/// own words are in the log.
[[nodiscard]] std::string lastError();

[[nodiscard]] bool permitted();

/// Ask the system for the permission hearing needs (where it needs one).
void askPermission();

} // namespace Kaiwa::Platform::Hearing
