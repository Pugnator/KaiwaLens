/// @file migration_macos.cc
/// @brief macOS has no old layout to move from (spec 028 T015): the first
/// Mac build already keeps each role in its Library folder.

#include "kaiwa/platform/migration.hh"

namespace Kaiwa::Platform::Migration
{

std::filesystem::path legacyDir(const std::string &)
{
    return {};
}

bool takeOldCopyNotice(const std::string &)
{
    return false;
}

} // namespace Kaiwa::Platform::Migration
