/// @file posix_internal.hh
/// @brief What the services Linux and macOS share tell each system's
/// platform file (spec 028 T010, research R11).
#pragma once

#include "kaiwa/platform/session.hh"

#include <cstdlib>
#include <string>
#include <vector>

namespace Kaiwa::Platform::Posix
{

/// Each shared service's line in the start-up log and `--log-session`.
ServiceChoice instanceChoice();
ServiceChoice processChoice();

/// The learner's languages as the system keeps them, most preferred first
/// ("ru-RU"): System Settings on macOS (macos/locale_macos.cc, spec 032
/// T034); nothing on Linux, where the environment says.
std::vector<std::string> systemPreferredLanguages();

/// std::getenv, in the one place that says why it is safe here: nothing in
/// the program writes its environment (no setenv, putenv or unsetenv), so
/// a read cannot race a writer however many threads read.
inline const char *environment(const char *name)
{
    return std::getenv(name); // NOLINT(concurrency-mt-unsafe) never written, see above
}

} // namespace Kaiwa::Platform::Posix
