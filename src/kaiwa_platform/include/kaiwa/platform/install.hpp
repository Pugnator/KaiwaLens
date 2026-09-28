/// @file install.hpp
/// @brief How this copy was installed, and whether its user can approve an
/// update that needs an administrator (spec 027 T013, research R7,
/// contracts/platform-install.md).
#pragma once

#include <filesystem>
#include <vector>

namespace Kaiwa::Platform::Install
{

enum class Mode
{
    CurrentUser, ///< Windows: this account only, in %LOCALAPPDATA%\Programs
    AllUsers,    ///< Windows: every account, in Program Files
    DevBuild,    ///< a build tree, on any system
    Package      ///< Linux: an AppImage or a distribution package
};

/// "current user", "all users", "build tree", "package".
const char *name(Mode mode);

/// The rule, pure: a build tree is a build tree wherever it is; a folder
/// under one of @p programFiles is an all-users install; anything else
/// is this account's. Windows paths: case and slash direction do not
/// matter, and only whole folder names match.
Mode modeFromPaths(const std::filesystem::path &executableDir, const std::vector<std::filesystem::path> &programFiles,
                   bool buildTree);

/// This process's mode, worked out once.
Mode mode();

/// Whether this account can approve an elevation: an administrator,
/// under UAC or not. Never on Linux, where the package manager updates.
bool canApprove();

} // namespace Kaiwa::Platform::Install
