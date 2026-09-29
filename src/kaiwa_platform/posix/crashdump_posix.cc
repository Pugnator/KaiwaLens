/// @file crashdump_posix.cc
/// @brief Crash dumps on Linux and macOS: the system's own core dumps and
/// crash reports stay (spec 027 T016, research R4; spec 028 R11); the
/// program writes none of its own.

#include "kaiwa/platform/crashdump.hh"

#include <csignal>
#include <cstdlib>

namespace Kaiwa::Platform::CrashDump
{

void install(const std::filesystem::path &, const std::string &, const std::string &)
{
}

void writeNow()
{
}

void crashNow()
{
    (void)std::raise(SIGSEGV);
    std::abort(); // not reached
}

} // namespace Kaiwa::Platform::CrashDump
