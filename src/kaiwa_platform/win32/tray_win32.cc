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

#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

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

HICON g_plainIcon = nullptr;  ///< the application's icon
HICON g_activeIcon = nullptr; ///< the same with the "a mode is on" dot, made once
bool g_active = false;

/// @p plain with a filled dot in its lower right corner, green with a light
/// ring so it shows on a dark and a light taskbar: the tray's "a mode is on"
/// (spec 067 T053), drawn as the Linux tray draws it. The icon's own pixels
/// are read with their alpha; nullptr when they cannot be.
HICON withDot(HICON plain)
{
    ICONINFO info{};
    if (plain == nullptr || !GetIconInfo(plain, &info))
    {
        return nullptr;
    }
    BITMAP bm{};
    GetObjectW(info.hbmColor != nullptr ? info.hbmColor : info.hbmMask, sizeof(bm), &bm);
    const int32_t size = bm.bmWidth;
    HICON out = nullptr;
    if (size > 0 && info.hbmColor != nullptr)
    {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = size;
        bi.bmiHeader.biHeight = -size; // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        const std::size_t count = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
        std::vector<uint8_t> pixels(count * 4, 0); // B, G, R, A
        std::vector<uint8_t> mask(count * 4, 0);
        HDC dc = GetDC(nullptr);
        const bool read =
            GetDIBits(dc, info.hbmColor, 0, static_cast<UINT>(size), pixels.data(), &bi, DIB_RGB_COLORS) == size &&
            GetDIBits(dc, info.hbmMask, 0, static_cast<UINT>(size), mask.data(), &bi, DIB_RGB_COLORS) == size;
        if (read)
        {
            // An icon without an alpha channel says what is transparent in its mask.
            bool anyAlpha = false;
            for (std::size_t i = 0; i < count; ++i)
            {
                anyAlpha = anyAlpha || pixels[i * 4 + 3] != 0;
            }
            if (!anyAlpha)
            {
                for (std::size_t i = 0; i < count; ++i)
                {
                    pixels[i * 4 + 3] = mask[i * 4] == 0 ? 255 : 0;
                }
            }
            const float radius = static_cast<float>(size) * 0.22f;
            const float centre = static_cast<float>(size) - radius - 1.0f;
            for (int32_t y = 0; y < size; ++y)
            {
                for (int32_t x = 0; x < size; ++x)
                {
                    const float dx = static_cast<float>(x) + 0.5f - centre;
                    const float dy = static_cast<float>(y) + 0.5f - centre;
                    const float distance = std::sqrt(dx * dx + dy * dy);
                    uint8_t *p = &pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(size) +
                                          static_cast<std::size_t>(x)) *
                                         4];
                    if (distance <= radius * 0.72f)
                    {
                        p[0] = 113, p[1] = 204, p[2] = 46, p[3] = 255; // green
                    }
                    else if (distance <= radius)
                    {
                        p[0] = 245, p[1] = 245, p[2] = 245, p[3] = 255; // the ring
                    }
                }
            }
            void *bits = nullptr;
            HBITMAP color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            HBITMAP emptyMask = CreateBitmap(size, size, 1, 1, nullptr);
            if (color != nullptr && bits != nullptr && emptyMask != nullptr)
            {
                std::memcpy(bits, pixels.data(), pixels.size());
                ICONINFO made{};
                made.fIcon = TRUE;
                made.hbmColor = color;
                made.hbmMask = emptyMask; // the alpha channel says what shows
                out = CreateIconIndirect(&made);
            }
            if (color != nullptr)
            {
                DeleteObject(color);
            }
            if (emptyMask != nullptr)
            {
                DeleteObject(emptyMask);
            }
        }
        ReleaseDC(nullptr, dc);
    }
    if (info.hbmColor != nullptr)
    {
        DeleteObject(info.hbmColor);
    }
    if (info.hbmMask != nullptr)
    {
        DeleteObject(info.hbmMask);
    }
    return out;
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
    g_plainIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(Win32::kAppIconResource));
    g_nid.hIcon = g_active && g_activeIcon != nullptr ? g_activeIcon : g_plainIcon;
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

void setActive(bool active)
{
    if (active == g_active)
    {
        return;
    }
    g_active = active;
    if (active && g_activeIcon == nullptr)
    {
        g_activeIcon = withDot(g_plainIcon != nullptr
                                   ? g_plainIcon
                                   : LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(Win32::kAppIconResource)));
        if (g_activeIcon == nullptr)
        {
            LOG_INFO("Tray: the \"on\" icon could not be made; the tooltip says the mode is on\n");
        }
    }
    if (!g_shown)
    {
        return; // show() puts up the right one
    }
    NOTIFYICONDATAW change = g_nid;
    change.uFlags = NIF_ICON;
    change.hIcon = active && g_activeIcon != nullptr ? g_activeIcon : g_plainIcon;
    g_nid.hIcon = change.hIcon;
    Shell_NotifyIconW(NIM_MODIFY, &change);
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
