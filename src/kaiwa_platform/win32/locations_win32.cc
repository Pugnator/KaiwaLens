/// @file locations_win32.cc
/// @brief Where things live on Windows (spec 026 T029, spec 027): beside the
/// executable in a build tree; the known folders otherwise (T005).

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
    // A build tree keeps the developer's habit (spec 027 T002).
    std::error_code ec;
    in.devBuild = std::filesystem::exists(in.executableDir / kBuildTreeMarker, ec);
    return in;
}

} // namespace Kaiwa::Platform::Locations
