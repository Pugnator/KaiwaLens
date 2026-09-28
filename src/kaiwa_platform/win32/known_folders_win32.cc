/// @file known_folders_win32.cc
/// @brief A Windows known folder as a path (spec 027): the locations, the
/// install mode and the move all ask for them.

#include "win32_internal.hpp"

#include <shlobj.h>

namespace Kaiwa::Platform::Win32
{

std::filesystem::path knownFolder(const GUID &id)
{
    PWSTR wide = nullptr;
    std::filesystem::path folder;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &wide)) && wide != nullptr)
    {
        folder = std::filesystem::path(wide); // UTF-16 throughout
    }
    CoTaskMemFree(wide); // freed even when the call fails
    return folder;
}

} // namespace Kaiwa::Platform::Win32
