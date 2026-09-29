/// @file install_macos.cc
/// @brief The install mode on macOS (spec 028 T015): a bundle, or a build
/// tree. The developer build has no self-update (FR-015): a newer build is
/// built from the source.

#include "../common/locations_process.hh"
#include "kaiwa/platform/install.hh"

namespace Kaiwa::Platform::Install
{

Mode mode()
{
    static const Mode detected =
        Locations::processLocationInputs("KaiwaLens").devBuild ? Mode::DevBuild : Mode::Package;
    return detected;
}

bool canApprove()
{
    return false;
}

} // namespace Kaiwa::Platform::Install
