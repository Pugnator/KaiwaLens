/// @file install_linux.cc
/// @brief The install mode on Linux (spec 027 T013): a package, or a build
/// tree. The package manager, not the program, installs updates.

#include "../common/locations_process.hpp"
#include "kaiwa/platform/install.hpp"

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
