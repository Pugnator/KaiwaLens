/// @file desktop_macos.cc
/// @brief Desktop entries on macOS (spec 028 T015): not applicable, as on
/// Windows. A bundle is its own entry: the Finder and Launchpad read its
/// Info.plist and icon.

#include "kaiwa/platform/desktop.hh"

namespace Kaiwa::Platform::Desktop
{

bool applies()
{
    return false;
}

Result ensure(const AppInfo &)
{
    return Result::NotApplicable;
}

bool remove(const std::string &)
{
    return false;
}

std::string lastError()
{
    return {};
}

} // namespace Kaiwa::Platform::Desktop
