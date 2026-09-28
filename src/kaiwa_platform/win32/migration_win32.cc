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

bool takeOldCopyNotice(const std::string &appId)
{
    // What the installer left (T022): UninstallPending 1 when the old copy
    // was not removed; 2 once the learner has been told.
    const std::wstring key = L"Software\\" + Win32::widen(appId) + L"\\Legacy";
    DWORD pending = 0;
    DWORD size = sizeof(pending);
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"UninstallPending", RRF_RT_REG_DWORD, nullptr, &pending, &size) !=
            ERROR_SUCCESS ||
        pending != 1)
    {
        return false;
    }
    // Still installed? Its uninstall entry says (two closing braces: the
    // old AppId lines escaped only the opening one). KaiwaLens was an
    // administrative install, in the 32-bit view; Kotoba Battle a per-user one.
    const bool kaiwa = appId == "KaiwaLens";
    const wchar_t *entry =
        kaiwa ? L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{7C4A4BA2-380B-4DA3-A600-31F195D8753F}}_is1"
              : L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{9E31C7D4-52A8-4F16-B7D9-8A4E0C2F61B3}}_is1";
    HKEY opened = nullptr;
    const bool stillThere = RegOpenKeyExW(kaiwa ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, entry, 0,
                                          KEY_READ | (kaiwa ? KEY_WOW64_32KEY : 0), &opened) == ERROR_SUCCESS;
    if (opened != nullptr)
    {
        RegCloseKey(opened);
    }
    // Told now, or removed by hand meanwhile: either way, not again.
    const DWORD next = stillThere ? 2 : 0;
    (void)RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), L"UninstallPending", REG_DWORD, &next, sizeof(next));
    return stillThere;
}

} // namespace Kaiwa::Platform::Migration
