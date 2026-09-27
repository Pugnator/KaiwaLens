/// @file desktop.hpp
/// @brief The application in the desktop's own menus (spec 026 FR-019,
/// T042).
///
/// On Windows the installer puts the shortcuts in place. An AppImage is a
/// single downloaded file that no package manager installed, so on its
/// first start it writes its own desktop entry and icons under
/// ~/.local/share, pointing at the file itself - and rewrites them when
/// the file moves. A build tree and a distribution package do nothing
/// here: one is not installed, the other was installed properly.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Kaiwa::Platform::Desktop
{

struct AppInfo
{
    std::string id;          ///< "org.kaiwalens.KotobaBattle": file names, Icon=, StartupWMClass=
    std::string name;        ///< "Kotoba Battle"
    std::string genericName; ///< "Japanese vocabulary game"
    std::string comment;
    std::vector<std::string> categories; ///< "Education", "Game"
};

enum class Result
{
    NotApplicable, ///< not an AppImage (Windows, a build tree, a package)
    Unchanged,     ///< already there and pointing at this file
    Written,       ///< first start: entry and icons written
    Updated,       ///< the file moved (or the entry was edited): rewritten
    Failed         ///< could not write; the reason is in lastError()
};

/// Whether this copy puts itself in the desktop's menus at all: a Linux
/// AppImage does; Windows (the installer does) and a build tree do not.
bool applies();

/// Integrate the running AppImage into the desktop, if it is one.
Result ensure(const AppInfo &app);

/// Remove the entry and the icons this application wrote; true when
/// nothing of it is left.
bool remove(const std::string &appId);

std::string lastError();

} // namespace Kaiwa::Platform::Desktop
