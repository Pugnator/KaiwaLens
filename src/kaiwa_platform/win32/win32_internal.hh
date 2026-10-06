/// @file win32_internal.hh
/// @brief What the Windows implementations share, and nothing outside
/// src/kaiwa_platform/win32 may include (spec 026).
#pragma once

#include <cstdint>
#include <windows.h>

#include <filesystem>
#include <string>
#include <string_view>

namespace Kaiwa::Platform::Win32
{

/// UTF-8 to the UTF-16 Windows wants; wide, so any language survives the
/// system code page (spec 024, FR-012).
std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view wide);

/// A known folder of this account (FOLDERID_...), in UTF-16 all the way;
/// empty when the shell has none (known_folders_win32.cc, spec 027).
std::filesystem::path knownFolder(const GUID &id);

/// The hidden window every system message for the application arrives at:
/// the tray's clicks, clipboard changes, session changes. Created by
/// Platform::init; nullptr before.
HWND messageWindow();

/// Called by the message window's procedure for the tray's callback
/// message (tray_win32.cc).
void onTrayMessage(HWND window, LPARAM what);

/// The tray's callback message.
constexpr UINT kTrayMessage = WM_USER + 1;

/// The application icon's resource id in both executables
/// (src/kaiwa_core/include/resources.h: AppIcon).
constexpr int32_t kAppIconResource = 101;

} // namespace Kaiwa::Platform::Win32
