/// @file platform.hh
/// @brief The platform boundary's lifetime (spec 026, contracts/platform-services.md).
///
/// The only code in the tree that speaks to an operating system is under
/// src/kaiwa_platform/win32 and linux/; tools/check_platform_boundary.py
/// fails on OS code anywhere else. These headers name no OS type: the one
/// handle they share is GLFW's window, which both systems have.
#pragma once

#include "kaiwa/platform/events.hh"
#include "kaiwa/platform/session.hh"

#include <string>
#include <vector>

namespace Kaiwa::Platform
{

struct Options
{
    std::string appId;    ///< "KaiwaLens" or "KotobaBattle": locations, locks, the desktop's app ID
    bool overlay = false; ///< needs windows placed over other applications (KaiwaLens)
};

/// What init() decided. Not ok: this application cannot run here. A
/// refusal the learner must hear about carries its code (Refusal::*) and
/// the English detail for the log; the application says it in the
/// learner's language (spec 032 T012). No code: a failure the platform
/// has only logged.
struct InitResult
{
    bool ok = true;
    std::string code;
    std::string detail;

    explicit operator bool() const
    {
        return ok;
    }
};

/// Detect the session, log it and every service's choice, and choose
/// implementations. Call BEFORE glfwInit: on Linux it selects GLFW's X11
/// platform (research R2).
InitResult init(const Options &options);

/// What init() found.
const SessionProfile &session();

/// Every boundary function's implementation and state, as init() logged
/// them - asked again, so a service started since says so.
std::vector<ServiceChoice> services();

/// The profile, the monitors and every service, one fact per line: what
/// `--log-session` prints. Call after glfwInit, or the monitors are missing.
std::vector<std::string> report();

/// `--log-session` (contracts/command-channel.md): init() for @p options,
/// GLFW for the monitors, report() on stderr in English, and everything
/// released again. The application exits 0 after it, whatever it found.
void printReport(const Options &options);

/// Once per frame on the main thread, before glfwPollEvents: moves what the
/// system has to say into the event queue. Never blocks.
void pump();

/// Release every service, in reverse order of use.
void shutdown();

} // namespace Kaiwa::Platform
