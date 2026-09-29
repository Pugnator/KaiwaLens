/// @file locations_macos.cc
/// @brief Where things live on macOS (spec 028 T014, research R13): the
/// per-user Library folders for a bundle, beside the bundle in a build tree.

#include "../common/locations_process.hh"
#include "../posix/posix_internal.hh"
#include "macos_internal.hh"
#include "util/self_path.hh"

#include <climits>
#include <unistd.h>

namespace Kaiwa::Platform
{

LocationInputs Locations::processLocationInputs(const std::string &appId)
{
    namespace fs = std::filesystem;
    LocationInputs in;
    in.appId = appId;
    in.macos = true;
    in.getenv = Posix::environment;
    in.executableDir = Util::selfPath().parent_path();
    // build/bin/kaiwa_cli, or build/bin/KaiwaLens.app/Contents/MacOS/kaiwa_app:
    // the marker is beside the bundle, never inside it.
    std::error_code ec;
    in.devBuild = fs::exists(buildTreeFolder(in.executableDir) / kBuildTreeMarker, ec);
    in.uid = std::to_string(::getuid());
    char temp[PATH_MAX];
    if (const std::size_t n = ::confstr(_CS_DARWIN_USER_TEMP_DIR, temp, sizeof temp); n > 0 && n <= sizeof temp)
    {
        in.userTempDir = fs::path(temp);
    }
    return in;
}

ServiceChoice MacOS::locationsChoice()
{
    const LocationInputs in = Locations::processLocationInputs("KaiwaLens");
    return {"Locations", in.devBuild ? "build-tree" : "library", ServiceState::Ready, {}};
}

} // namespace Kaiwa::Platform
