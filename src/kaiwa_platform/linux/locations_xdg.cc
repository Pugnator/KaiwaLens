/// @file locations_xdg.cc
/// @brief Where things live on Linux (spec 026 T029): the XDG folders for
/// an installed or packaged copy, beside the binary in a build tree.

#include "../common/locations_process.hpp"
#include "linux_internal.hpp"

#include <unistd.h>

namespace Kaiwa::Platform
{

LocationInputs Locations::processLocationInputs(const std::string &appId)
{
    namespace fs = std::filesystem;
    LocationInputs in;
    in.appId = appId;
    in.windows = false;
    in.getenv = Linux::environment;
    // The binary's own folder: inside an AppImage that is the image's
    // mount, where the resources are ($APPDIR), not where the image lies.
    std::error_code ec;
    in.executableDir = fs::read_symlink("/proc/self/exe", ec).parent_path();
    const char *image = Linux::environment("APPIMAGE");
    in.devBuild = (image == nullptr || *image == '\0') && fs::exists(in.executableDir / kBuildTreeMarker, ec);
    in.uid = std::to_string(::getuid());
    return in;
}

ServiceChoice Linux::locationsChoice()
{
    const LocationInputs in = Locations::processLocationInputs("KaiwaLens");
    return {"Locations", in.devBuild ? "build-tree" : "xdg", ServiceState::Ready, {}};
}

} // namespace Kaiwa::Platform
