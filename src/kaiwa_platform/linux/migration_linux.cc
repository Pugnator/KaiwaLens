/// @file migration_linux.cc
/// @brief Linux had no old layout to move from (spec 027 T020): spec 026's
/// packages wrote to the XDG folders from the start.

#include "kaiwa/platform/migration.hpp"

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
