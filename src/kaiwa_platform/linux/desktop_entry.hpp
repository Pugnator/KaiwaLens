/// @file desktop_entry.hpp
/// @brief The desktop entry and icons of an AppImage, as pieces the tests
/// can drive with a temporary home (spec 026 T042).
#pragma once

#include "kaiwa/platform/desktop.hpp"

#include <filesystem>
#include <functional>
#include <string>

namespace Kaiwa::Platform::Linux
{

/// @p path as one Exec= argument: quoted, with the characters the Desktop
/// Entry Specification reserves escaped, and then escaped again as a
/// string value (so a backslash in the path is written as four).
std::string quoteExec(const std::string &path);

/// The whole .desktop file for @p app, launching @p appImage.
std::string renderDesktopEntry(const Desktop::AppInfo &app, const std::string &appImage);

/// Where per-user desktop data lives: $XDG_DATA_HOME, else ~/.local/share.
std::filesystem::path dataHome(const std::function<const char *(const char *)> &getenv);

/// Write or refresh @p app's entry under @p home/applications and copy its
/// icons from @p appDir/usr/share/icons/hicolor to @p home/icons/hicolor.
Desktop::Result integrate(const Desktop::AppInfo &app, const std::string &appImage, const std::filesystem::path &appDir,
                          const std::filesystem::path &home, std::string &error);

/// Remove what integrate() wrote for @p appId under @p home.
bool removeIntegration(const std::string &appId, const std::filesystem::path &home, std::string &error);

} // namespace Kaiwa::Platform::Linux
