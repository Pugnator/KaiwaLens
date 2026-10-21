/// @file tray_win32.cc
/// @brief The tray icon on Windows: Shell_NotifyIcon and a popup menu,
/// moved from kaiwa_app's main.cc and tray.cc (spec 026 T018).
///
/// The menu is asked of the application each time it opens, as tray.cc
/// built it on every right-click - so it is always in the current language
/// and says what is true now - and the choice is posted as TrayCommand
/// instead of being acted on inside the window procedure.

#include "kaiwa/platform/tray.hh"
#include "win32_internal.hh"

#include <shellapi.h>

#include "logger/log.hpp"

#include <iterator>

namespace Kaiwa::Platform
{

namespace
{
NOTIFYICONDATAW g_nid{};
bool g_shown = false;
std::function<TrayMenu()> g_menu;

/// Build @p items into @p menu; nested items become submenus.
void fill(HMENU menu, const std::vector<TrayItem> &items)
{
    for (const auto &item : items)
    {
        if (item.separator)
        {
            InsertMenuW(menu, static_cast<UINT>(-1), MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
            continue;
        }
        UINT flags = MF_BYPOSITION | MF_STRING;
        flags |= item.enabled ? 0 : MF_GRAYED;
        flags |= item.checkable && item.checked ? MF_CHECKED : 0;
        const std::wstring label = Win32::widen(item.label);
        if (!item.submenu.empty())
        {
            HMENU sub = CreatePopupMenu();
            fill(sub, item.submenu);
            InsertMenuW(menu, static_cast<UINT>(-1), flags | MF_POPUP, reinterpret_cast<UINT_PTR>(sub), label.c_str());
        }
        else
        {
            InsertMenuW(menu, static_cast<UINT>(-1), flags, static_cast<UINT_PTR>(item.id), label.c_str());
        }
    }
}

void copyTip(const std::string &tooltip)
{
    // szTip is a fixed 128-unit buffer: the end is cut, never the start,
    // which carries the name and the version.
    const std::wstring tip = Win32::widen(tooltip);
    wcsncpy(g_nid.szTip, tip.c_str(), std::size(g_nid.szTip) - 1);
    g_nid.szTip[std::size(g_nid.szTip) - 1] = L'\0';
}
} // namespace

namespace Win32
{
void onTrayMessage(HWND window, LPARAM what)
{
    switch (what)
    {
    case WM_LBUTTONDOWN:
        LOG_DEBUG("Tray icon clicked\n");
        break;
    case WM_LBUTTONDBLCLK:
        LOG_DEBUG("Tray icon double clicked\n");
        break;
    case WM_RBUTTONDOWN:
    {
        LOG_DEBUG("Tray icon right button clicked\n");
        if (!g_menu)
        {
            break;
        }
        POINT at;
        GetCursorPos(&at);
        SetForegroundWindow(window);
        HMENU menu = CreatePopupMenu();
        if (menu == nullptr)
        {
            break;
        }
        fill(menu, g_menu().items);
        const BOOL chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, 0, window, nullptr);
        DestroyMenu(menu);
        if (chosen != 0)
        {
            post(TrayCommand{chosen});
        }
        break;
    }
    default:
        break;
    }
}
} // namespace Win32

namespace Tray
{

bool show(const std::string &tooltip, std::function<TrayMenu()> menu)
{
    g_menu = std::move(menu);
    g_nid = NOTIFYICONDATAW{};
    g_nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_nid.hWnd = Win32::messageWindow();
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = Win32::kTrayMessage;
    g_nid.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(Win32::kAppIconResource));
    // Registered WITH the tooltip already in it: the icon exists for a while
    // before the app has anything else to say, and hovering during that
    // time used to show a bare name.
    copyTip(tooltip);
    g_shown = Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE;
    if (!g_shown)
    {
        LOG_INFO("Tray: the icon was not added (error {})\n", GetLastError());
    }
    return g_shown;
}

void setTooltip(const std::string &tooltip)
{
    if (!g_shown)
    {
        return;
    }
    copyTip(tooltip);
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void setActive(bool)
{
    // Stand-in (spec 067 T053): the "on" icon is the Windows half's to draw;
    // the tooltip already says the mode is on.
}

void notify(const std::string &title, const std::string &text)
{
    if (!g_shown)
    {
        return;
    }
    NOTIFYICONDATAW balloon = g_nid;
    balloon.uFlags = NIF_INFO;
    balloon.dwInfoFlags = NIIF_WARNING;
    const std::wstring t = Win32::widen(title);
    const std::wstring b = Win32::widen(text);
    wcsncpy(balloon.szInfoTitle, t.c_str(), std::size(balloon.szInfoTitle) - 1);
    balloon.szInfoTitle[std::size(balloon.szInfoTitle) - 1] = L'\0';
    wcsncpy(balloon.szInfo, b.c_str(), std::size(balloon.szInfo) - 1);
    balloon.szInfo[std::size(balloon.szInfo) - 1] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &balloon);
}

ServiceState state()
{
    return g_shown ? ServiceState::Ready : ServiceState::Unavailable;
}

void remove()
{
    if (g_shown)
    {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_shown = false;
    }
}

} // namespace Tray

} // namespace Kaiwa::Platform
