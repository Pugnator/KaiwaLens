/// @file migration_win32.cc
/// @brief Where the old install folder is on Windows (spec 027 T020,
/// research R3).

#include "kaiwa/platform/migration.hpp"
#include "win32_internal.hpp"

#include <knownfolders.h>

namespace Kaiwa::Platform::Migration
{

std::filesystem::path legacyDir(const std::string &appId)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    // The new installer's record of the install it replaced (T022).
    const std::wstring key = L"Software\\" + Win32::widen(appId) + L"\\Legacy";
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"InstallLocation", RRF_RT_REG_SZ, nullptr, nullptr, &size) ==
            ERROR_SUCCESS &&
        size > sizeof(wchar_t))
    {
        std::wstring value(size / sizeof(wchar_t), L'\0');
        if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"InstallLocation", RRF_RT_REG_SZ, nullptr, value.data(),
                         &size) == ERROR_SUCCESS)
        {
            value.resize(value.find(L'\0'));
            const fs::path recorded(value);
            if (fs::is_directory(recorded, ec))
            {
                return recorded;
            }
        }
    }
    // No record (an update that did not come through the new installer):
    // the old default place, when it still holds the learner's databases.
    const fs::path roaming = Win32::knownFolder(FOLDERID_RoamingAppData);
    if (!roaming.empty())
    {
        const fs::path old = roaming / Win32::widen(appId);
        if (fs::is_directory(old / "db", ec))
        {
            return old;
        }
    }
    return {};
}

} // namespace Kaiwa::Platform::Migration
