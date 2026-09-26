/// @file session_lock.hpp
/// @brief Knowing when the learner's session is locked (spec 026 R11).
#pragma once

#include "kaiwa/platform/events.hpp"

namespace Kaiwa::Platform::SessionLock
{

/// Post SessionLocked / SessionUnlocked. A system that cannot tell is
/// logged and left alone: nothing depends on it enough to stop the
/// application (on Windows a failed registration used to exit the process).
void watch();

ServiceState state();

} // namespace Kaiwa::Platform::SessionLock
