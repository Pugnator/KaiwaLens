/// @file desktop_win32.cc
/// @brief Desktop integration on Windows: the installer's (spec 026 T042).
/// The Start menu and desktop shortcuts come from kaiwa.iss and
/// kotoba.iss; the application has nothing to write.

#include "kaiwa/platform/desktop.hpp"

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
    return true; // nothing of the application's own to remove
}

std::string lastError()
{
    return {};
}

} // namespace Kaiwa::Platform::Desktop
