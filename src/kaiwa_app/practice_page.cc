/**
 * @file practice_page.cc
 * @brief Somewhere to practise reading. See the header.
 */

#include "practice_page.hpp"
#include "rc.hpp" // AppIcon

#include "kaiwa_app.hpp"
#include "kaiwa_theme.hpp"
#include "logger/log.hpp"
#include "tour_anchors.hpp"
#include "tour_script.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <array>
#include <shellscalingapi.h>

namespace PracticePage
{

namespace
{
constexpr wchar_t kClass[] = L"KaiwaPracticePage";

/**
 * The practice text. Written for KaiwaLens rather than taken from the
 * sentence data, and chosen so each line exercises a part of the word card
 * (FR-014) - which tst_practice_words.cc checks against the dictionaries
 * rather than trusting this comment:
 *
 *   日本語を勉強しています。    kanji, and example sentences
 *   橋の上で箸を落としました。  橋 and 箸: both はし, told apart only by
 *                               pitch accent - the card's pitch line
 *   ありがとうございます。      written only in kana
 *
 * UTF-16 escapes generated from the text above, never typed by hand
 * (constitution, Line endings).
 */
constexpr std::array<const wchar_t *, 3> kLines = {
    // 日本語を勉強しています。
    L"\x65E5\x672C\x8A9E\x3092\x52C9\x5F37\x3057\x3066\x3044\x307E\x3059\x3002",
    // 橋の上で箸を落としました。
    L"\x6A4B\x306E\x4E0A\x3067\x7BB8\x3092\x843D\x3068\x3057\x307E\x3057\x305F\x3002",
    // ありがとうございます。
    L"\x3042\x308A\x304C\x3068\x3046\x3054\x3056\x3044\x307E\x3059\x3002",
};

/// Kept apart from the Japanese at the foot of the page, so a box drawn
/// around the Japanese does not catch English with it.

HWND g_window = nullptr;
bool g_providerRegistered = false;

unsigned dpiOf(HWND hwnd)
{
    const UINT dpi = hwnd != nullptr ? GetDpiForWindow(hwnd) : 96;
    return dpi == 0 ? 96 : dpi;
}

int scaled(int base, unsigned dpi)
{
    return MulDiv(base, static_cast<int>(dpi), 96);
}

COLORREF colour(const ImVec4 &c)
{
    const auto channel = [](float v) { return static_cast<BYTE>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return RGB(channel(c.x), channel(c.y), channel(c.z));
}

/// A Japanese interface face: Yu Gothic UI, which every Windows 10 has, or
/// Meiryo where it does not. Checked rather than assumed - GDI silently
/// substitutes a missing face, and a substitute can lack the kana.
HFONT japaneseFont(HDC dc, int pixels)
{
    for (const wchar_t *face : {L"Yu Gothic UI", L"Meiryo"})
    {
        HFONT font = CreateFontW(-pixels, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, SHIFTJIS_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
        HGDIOBJ old = SelectObject(dc, font);
        wchar_t got[LF_FACESIZE] = {};
        GetTextFaceW(dc, LF_FACESIZE, got);
        SelectObject(dc, old);
        if (lstrcmpiW(got, face) == 0)
        {
            return font;
        }
        DeleteObject(font);
    }
    return CreateFontW(-pixels, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, SHIFTJIS_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, nullptr);
}

void paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client{};
    GetClientRect(hwnd, &client);
    const unsigned dpi = dpiOf(hwnd);
    const KaiwaPalette &p = kaiwaTheme();

    HBRUSH paper = CreateSolidBrush(colour(p.surface));
    FillRect(dc, &client, paper);
    DeleteObject(paper);
    SetBkMode(dc, TRANSPARENT);

    const int margin = scaled(40, dpi);
    HFONT big = japaneseFont(dc, scaled(34, dpi));
    HGDIOBJ old = SelectObject(dc, big);
    SetTextColor(dc, colour(p.ink));
    int y = margin;
    const int lineGap = scaled(22, dpi);
    for (const wchar_t *line : kLines)
    {
        RECT r{margin, y, client.right - margin, client.bottom};
        DrawTextW(dc, line, -1, &r, DT_SINGLELINE | DT_NOPREFIX);
        SIZE size{};
        GetTextExtentPoint32W(dc, line, lstrlenW(line), &size);
        y += size.cy + lineGap;
    }

    HFONT small =
        CreateFontW(-scaled(13, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                    CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    SelectObject(dc, small);
    SetTextColor(dc, colour(p.inkSoft));
    // Wrapped and anchored to the bottom: one line in English, possibly two
    // in a longer language (spec 024, FR-009).
    const std::wstring footnote = KaiwaUI::Text::wide(KaiwaUI::Text::tr("practice.footnote"));
    RECT foot{margin, 0, client.right - margin, 0};
    DrawTextW(dc, footnote.c_str(), -1, &foot, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    const int footBottom = client.bottom - scaled(12, dpi);
    foot = RECT{margin, footBottom - (foot.bottom - foot.top), client.right - margin, footBottom};
    DrawTextW(dc, footnote.c_str(), -1, &foot, DT_WORDBREAK | DT_NOPREFIX);

    SelectObject(dc, old);
    DeleteObject(big);
    DeleteObject(small);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_PAINT:
        paint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DPICHANGED:
    {
        // Dragged onto a monitor with other scaling: take the size Windows
        // suggests, so the text stays the same apparent size.
        const RECT *suggested = reinterpret_cast<const RECT *>(lParam);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_CLOSE:
        // Hidden, not destroyed: reopening is instant and keeps its place.
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

std::optional<Tour::Rect> where()
{
    RECT r{};
    if (g_window == nullptr || !IsWindowVisible(g_window) || IsIconic(g_window) || !GetWindowRect(g_window, &r))
    {
        return std::nullopt;
    }
    return Tour::Rect{r.left, r.top, r.right, r.bottom};
}
} // namespace

void open()
{
    if (g_window == nullptr)
    {
        HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = proc;
        wc.hInstance = instance;
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        // KaiwaLens's own icon, in the title bar and the taskbar, as its
        // other windows have it; the generic one only where an executable
        // carries none (the UI test host).
        wc.hIcon = LoadIcon(instance, MAKEINTRESOURCE(AppIcon));
        wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(AppIcon), IMAGE_ICON,
                                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        if (wc.hIcon == nullptr)
        {
            wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
        }
        RegisterClassExW(&wc);
        g_window = CreateWindowExW(0, kClass, KaiwaUI::Text::wide(KaiwaUI::Text::tr("practice.title")).c_str(),
                                   WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, CW_USEDEFAULT,
                                   CW_USEDEFAULT, 1, 1, nullptr, nullptr, instance, nullptr);
        if (g_window == nullptr)
        {
            LOG_INFO("Practice page: could not create its window (error {})\n", GetLastError());
            return;
        }
    }
    if (!g_providerRegistered)
    {
        TourAnchors::provide(std::string(Tour::Anchor::PracticePage), where);
        g_providerRegistered = true;
    }

    // Centred on the monitor under the pointer, sized for that monitor's
    // scaling: the learner is looking where their pointer is.
    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    UINT dpiX = 96;
    UINT dpiY = 96;
    if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
    {
        dpiX = 96;
    }
    const RECT &work = info.rcWork;
    const int w = std::min(scaled(760, dpiX), static_cast<int>(work.right - work.left));
    const int h = std::min(scaled(400, dpiX), static_cast<int>(work.bottom - work.top));
    const int x = work.left + ((work.right - work.left) - w) / 2;
    const int y = work.top + ((work.bottom - work.top) - h) / 3;

    if (!IsWindowVisible(g_window) || IsIconic(g_window))
    {
        SetWindowPos(g_window, HWND_TOP, x, y, w, h, SWP_SHOWWINDOW);
        ShowWindow(g_window, SW_RESTORE);
    }
    // In front of whatever else is open, so the hole the tour cuts over
    // it shows the page and not a browser that happened to be on top.
    SetForegroundWindow(g_window);
    InvalidateRect(g_window, nullptr, FALSE);
}

bool isOpen()
{
    return where().has_value();
}

void close()
{
    if (g_window != nullptr)
    {
        ShowWindow(g_window, SW_HIDE);
    }
}

void refreshText()
{
    if (g_window != nullptr)
    {
        SetWindowTextW(g_window, KaiwaUI::Text::wide(KaiwaUI::Text::tr("practice.title")).c_str());
        InvalidateRect(g_window, nullptr, FALSE); // the footnote is looked up when painted
    }
}

void shutdown()
{
    if (g_window != nullptr)
    {
        DestroyWindow(g_window);
        g_window = nullptr;
    }
}

} // namespace PracticePage
