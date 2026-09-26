/// @file locations_process.hpp
/// @brief The running process's LocationInputs, from each system (spec 026
/// T029): common/locations.cc applies the rule to them.
#pragma once

#include "kaiwa/platform/locations.hpp"

namespace Kaiwa::Platform::Locations
{

/// A build tree marks itself with this file beside its binaries
/// (src/kaiwa_platform/CMakeLists.txt writes it on Linux); an installed or
/// packaged copy has none.
inline constexpr const char *kBuildTreeMarker = ".kaiwa-build-tree";

/// @p appId's inputs for this process: its folder, its environment,
/// whether it is a build tree.
LocationInputs processLocationInputs(const std::string &appId);

} // namespace Kaiwa::Platform::Locations
