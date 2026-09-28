/// @file install_win32.cc
/// @brief The install mode and the right to approve an elevation on
/// Windows (spec 027 T013, research R7).

#include "../common/locations_process.hpp"
#include "kaiwa/platform/install.hpp"
#include "logger/log.hpp"
#include "win32_internal.hpp"

#include <knownfolders.h>
#include <shlobj.h>

namespace Kaiwa::Platform::Install
{

namespace
{
std::filesystem::path knownFolder(REFKNOWNFOLDERID id)
{
    PWSTR wide = nullptr;
    std::filesystem::path folder;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &wide)) && wide != nullptr)
    {
        folder = std::filesystem::path(wide);
    }
    CoTaskMemFree(wide);
    return folder;
}

Mode detect()
{
    // The same inputs the locations are worked out from.
    const LocationInputs in = Locations::processLocationInputs("KaiwaLens");
    return modeFromPaths(in.executableDir, {knownFolder(FOLDERID_ProgramFiles), knownFolder(FOLDERID_ProgramFilesX86)},
                         in.devBuild);
}

bool isAdministrator()
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID admins = nullptr;
    if (AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                 &admins) == FALSE)
    {
        return false;
    }
    BOOL member = FALSE;
    const bool ok = CheckTokenMembership(nullptr, admins, &member) != FALSE;
    FreeSid(admins);
    return ok && member != FALSE;
}
} // namespace

Mode mode()
{
    static const Mode detected = detect();
    return detected;
}

bool canApprove()
{
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) == FALSE)
    {
        LOG_ERROR("Install: the process token was not opened (error {})\n", GetLastError());
        return false;
    }
    TOKEN_ELEVATION_TYPE type = TokenElevationTypeDefault;
    DWORD size = 0;
    const bool read = GetTokenInformation(token, TokenElevationType, &type, sizeof(type), &size) != FALSE;
    CloseHandle(token);
    if (!read)
    {
        LOG_ERROR("Install: the token's elevation type was not read (error {})\n", GetLastError());
        return false;
    }
    // Limited: an administrator under UAC, who is asked. Full: already
    // elevated. Default: UAC is off, or this is a standard account.
    return type != TokenElevationTypeDefault || isAdministrator();
}

} // namespace Kaiwa::Platform::Install
