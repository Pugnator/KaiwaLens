/// @file install_rules.cc
/// @brief The install mode from where the executable is, as a pure rule
/// (spec 027 T013, research R7).

#include "kaiwa/platform/install.hpp"

#include <algorithm>
#include <string>

namespace Kaiwa::Platform::Install
{

namespace
{
/// A Windows path as one comparable string: forward slashes, lower case
/// (ASCII: Program Files is named in it), no trailing slash.
std::string comparable(const std::filesystem::path &path)
{
    std::string s = path.generic_string();
    std::ranges::replace(s, '\\', '/');
    std::ranges::transform(s, s.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    while (s.size() > 1 && s.back() == '/')
    {
        s.pop_back();
    }
    return s;
}
} // namespace

const char *name(Mode mode)
{
    switch (mode)
    {
    case Mode::CurrentUser:
        return "current user";
    case Mode::AllUsers:
        return "all users";
    case Mode::DevBuild:
        return "build tree";
    case Mode::Package:
        return "package";
    }
    return "?";
}

Mode modeFromPaths(const std::filesystem::path &executableDir, const std::vector<std::filesystem::path> &programFiles,
                   bool buildTree)
{
    if (buildTree)
    {
        return Mode::DevBuild;
    }
    const std::string exe = comparable(executableDir);
    for (const auto &folder : programFiles)
    {
        const std::string pf = comparable(folder);
        if (!pf.empty() && exe.size() > pf.size() && exe.starts_with(pf) && exe[pf.size()] == '/')
        {
            return Mode::AllUsers;
        }
    }
    return Mode::CurrentUser;
}

} // namespace Kaiwa::Platform::Install
