/// @file platform.hpp
/// @brief The platform boundary's lifetime (spec 026, contracts/platform-services.md).
///
/// The only code in the tree that speaks to an operating system is under
/// src/kaiwa_platform/win32 and linux/; tools/check_platform_boundary.py
/// fails on OS code anywhere else. These headers name no OS type: the one
/// handle they share is GLFW's window, which both systems have.
#pragma once

#include "kaiwa/platform/events.hpp"
#include "kaiwa/platform/session.hpp"

#include <string>

namespace Kaiwa::Platform
{

struct Options
{
    std::string appId;    ///< "KaiwaLens" or "KotobaBattle": locations, locks, the desktop's app ID
    bool overlay = false; ///< needs windows placed over other applications (KaiwaLens)
};

/// Detect the session, log it and every service's choice, and choose
/// implementations. Call BEFORE glfwInit: on Linux it selects GLFW's X11
/// platform (research R2). False: this application cannot run here, and
/// the learner has already been told why.
bool init(const Options &options);

/// What init() found.
const SessionProfile &session();

/// Once per frame on the main thread, before glfwPollEvents: moves what the
/// system has to say into the event queue. Never blocks.
void pump();

/// Release every service, in reverse order of use.
void shutdown();

} // namespace Kaiwa::Platform
