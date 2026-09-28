/// @file locations_win32.cc
/// @brief Where things live on Windows (spec 026 T029, spec 027): beside the
/// executable in a build tree; the known folders otherwise (T005).

#include "../common/locations_process.hpp"
#include "kaiwa/platform/process.hpp"
#include "logger/log.hpp"
#include "win32_internal.hpp"

#include <knownfolders.h>
#include <shlobj.h>

#include <cstdlib>

namespace Kaiwa::Platform::Locations
{

namespace
{
/// A known folder of this account: from the shell, else from @p variable,
/// else empty, and the rule then falls back to the program folder. Each
/// fallback says why.
std::filesystem::path knownFolder(REFKNOWNFOLDERID id, const char *variable)
{
    PWSTR wide = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &wide);
    std::filesystem::path folder;
    if (SUCCEEDED(hr) && wide != nullptr)
    {
        folder = std::filesystem::path(wide);
    }
    CoTaskMemFree(wide); // freed even when the call fails
    if (!folder.empty())
    {
        return folder;
    }
    LOG_ERROR("Locations: the shell gave no %{} (0x{:08x})\n", variable, static_cast<unsigned long>(hr));
    // Through UTF-16, for the same reason as the executable's folder.
    const wchar_t *value = _wgetenv(Win32::widen(variable).c_str());
    if (value != nullptr && *value != L'\0')
    {
        return std::filesystem::path(value);
    }
    LOG_ERROR("Locations: no %{} either; files stay in the program folder\n", variable);
    return {};
}
} // namespace

LocationInputs processLocationInputs(const std::string &appId)
{
    LocationInputs in;
    in.appId = appId;
    in.windows = true;
    in.getenv = [](const char *name) { return std::getenv(name); };
    // Through UTF-16: a narrow path is read in the ANSI code page on MinGW,
    // which would lose a folder name outside it.
    in.executableDir = std::filesystem::path(Win32::widen(Process::selfPath())).parent_path();
    // A build tree keeps the developer's habit (spec 027 T002).
    std::error_code ec;
    in.devBuild = std::filesystem::exists(in.executableDir / kBuildTreeMarker, ec);
    if (!in.devBuild)
    {
        // Spec 027 T005: settings roam; the rest stays on this machine.
        in.roamingAppData = knownFolder(FOLDERID_RoamingAppData, "APPDATA");
        in.localAppData = knownFolder(FOLDERID_LocalAppData, "LOCALAPPDATA");
    }
    return in;
}

} // namespace Kaiwa::Platform::Locations
