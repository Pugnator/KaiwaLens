/// @file locations_win32.cc
/// @brief Where things live on Windows: beside the executable, as always
/// (spec 026 T029).

#include "../common/locations_process.hpp"
#include "kaiwa/platform/process.hpp"
#include "win32_internal.hpp"

#include <cstdlib>

namespace Kaiwa::Platform::Locations
{

LocationInputs processLocationInputs(const std::string &appId)
{
    LocationInputs in;
    in.appId = appId;
    in.windows = true;
    in.getenv = [](const char *name) { return std::getenv(name); };
    // Through UTF-16: a narrow path is read in the ANSI code page on MinGW,
    // which would lose a folder name outside it.
    in.executableDir = std::filesystem::path(Win32::widen(Process::selfPath())).parent_path();
    return in;
}

} // namespace Kaiwa::Platform::Locations
