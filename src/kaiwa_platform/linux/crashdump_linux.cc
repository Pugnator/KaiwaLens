/// @file crashdump_linux.cc
/// @brief Crash dumps on Linux: the system's core dumps stay (spec 027
/// T016, research R4); the program writes none of its own.

#include "kaiwa/platform/crashdump.hpp"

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
