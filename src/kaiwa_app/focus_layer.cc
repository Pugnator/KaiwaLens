/**
 * @file focus_layer.cc
 * @brief What the focus tour draws (spec 023). See the header.
 */

#include "focus_layer.hpp"
// Native Win32 and GDI until the tour's windows move to GLFW + ImGui on
// both systems (spec 026 T078); windows.h no longer comes in through
// kaiwa_app.hpp.
#include <windows.h>

#include "kaiwa_app.hpp"
#include "kaiwa_theme.hpp"
#include "logger/log.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <atomic>
#include <vector>

namespace FocusLayer
{

namespace
{
constexpr wchar_t kDimClass[] = L"KaiwaTourDim";
constexpr wchar_t kCaptionClass[] = L"KaiwaTourCaption";

/// How dark the dim is. [H] - dark enough that the lit element is plainly
/// the thing to look at, light enough that the learner can still see what
/// the rest of their screen was.
constexpr BYTE kDimAlpha = 150;
/// Rounded corners on the hole, in 96-dpi pixels.
constexpr int kHoleRadius = 12;

HWND g_dim = nullptr;
HWND g_caption = nullptr;
CaptionView g_view;
unsigned g_dpi = 96;
std::atomic<int> g_action{static_cast<int>(Action::None)};

// What is on screen now, so an unchanged step costs nothing: no region
// rebuilt, no repaint, no z-order shuffle.
Tour::Rect g_shownMonitor;
std::optional<Tour::Rect> g_shownHole;
Tour::Rect g_shownCaption;
bool g_dimShown = false;

struct Button
{
    RECT rect{};
    Action action = Action::None;
    std::wstring label;
    bool primary = false;
};
std::vector<Button> g_buttons;
int g_hover = -1;

int scaled(int base, unsigned dpi)
{
    return MulDiv(base, static_cast<int>(dpi), 96);
}

COLORREF colour(const ImVec4 &c)
{
    const auto channel = [](float v) { return static_cast<BYTE>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return RGB(channel(c.x), channel(c.y), channel(c.z));
}

// ── Fonts, per monitor scaling ─────────────────────────────────────────
struct Fonts
{
    unsigned dpi = 0;
    HFONT title = nullptr;
    HFONT body = nullptr;
    HFONT small = nullptr;
};
Fonts g_fonts;

HFONT makeFont(int pixels, int weight)
{
    // Segoe UI: the Windows interface face. The captions are English
    // (spec 023, Assumptions); nothing Japanese is drawn here.
    return CreateFontW(-pixels, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
}

const Fonts &fontsFor(unsigned dpi)
{
    if (g_fonts.dpi != dpi)
    {
        for (HFONT font : {g_fonts.title, g_fonts.body, g_fonts.small})
        {
            if (font != nullptr)
            {
                DeleteObject(font);
            }
        }
        g_fonts.dpi = dpi;
        g_fonts.title = makeFont(scaled(18, dpi), FW_SEMIBOLD);
        g_fonts.body = makeFont(scaled(15, dpi), FW_NORMAL);
        g_fonts.small = makeFont(scaled(12, dpi), FW_NORMAL);
    }
    return g_fonts;
}

// ── The caption's geometry, shared by measuring and painting ──────────
struct CaptionGeometry
{
    RECT title{};
    RECT position{};
    RECT body{};
    std::vector<Button> buttons;
    int height = 0;
};

int textHeight(HDC dc, HFONT font, const std::wstring &text, int width, UINT flags)
{
    if (text.empty() || width <= 0)
    {
        return 0;
    }
    SelectObject(dc, font);
    RECT r{0, 0, width, 0};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r, flags | DT_CALCRECT);
    return r.bottom - r.top;
}

int textWidth(HDC dc, HFONT font, const std::wstring &text)
{
    SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    return size.cx;
}

CaptionGeometry layoutCaption(HDC dc, const CaptionView &view, int width, unsigned dpi)
{
    const Fonts &fonts = fontsFor(dpi);
    const int pad = scaled(18, dpi);
    const int gap = scaled(10, dpi);
    const int inner = width - 2 * pad;

    CaptionGeometry g;
    int y = pad;

    // "Step 2 of 6", top right, beside the title.
    const int positionWidth = view.position.empty() ? 0 : textWidth(dc, fonts.small, view.position);
    const int titleWidth = std::max(1, inner - (positionWidth > 0 ? positionWidth + gap : 0));
    const int titleH = textHeight(dc, fonts.title, view.title, titleWidth, DT_WORDBREAK);
    g.title = RECT{pad, y, pad + titleWidth, y + titleH};
    g.position = RECT{width - pad - positionWidth, y, width - pad, y + titleH};
    y += titleH + (titleH > 0 ? gap : 0);

    const int bodyH = textHeight(dc, fonts.body, view.body, inner, DT_WORDBREAK);
    g.body = RECT{pad, y, pad + inner, y + bodyH};
    y += bodyH + gap;

    // Buttons, right-aligned: Leave, Skip, then the primary Next.
    const int buttonH = scaled(32, dpi);
    const int buttonPad = scaled(14, dpi);
    const int buttonGap = scaled(8, dpi);
    struct Want
    {
        const std::wstring *label;
        Action action;
        bool primary;
    };
    const Want wants[] = {
        {&view.leaveLabel, Action::Leave, false},
        {&view.skipLabel, Action::Skip, false},
        {&view.nextLabel, Action::Next, true},
    };
    int x = width - pad;
    std::vector<Button> row;
    for (auto it = std::rbegin(wants); it != std::rend(wants); ++it)
    {
        if (it->label->empty())
        {
            continue;
        }
        const int w = textWidth(dc, fonts.body, *it->label) + 2 * buttonPad;
        row.push_back(Button{RECT{x - w, y, x, y + buttonH}, it->action, *it->label, it->primary});
        x -= w + buttonGap;
    }
    std::reverse(row.begin(), row.end());
    g.buttons = std::move(row);
    y += buttonH;

    g.height = y + pad;
    return g;
}

// ── Painting ───────────────────────────────────────────────────────────
void paintCaption(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC screen = BeginPaint(hwnd, &ps);
    RECT client{};
    GetClientRect(hwnd, &client);
    const int w = client.right;
    const int h = client.bottom;

    // Double-buffered: a caption that repaints under the pointer as a
    // button lights up must not flicker.
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);

    const KaiwaPalette &p = kaiwaTheme();
    const Fonts &fonts = fontsFor(g_dpi);

    HBRUSH background = CreateSolidBrush(colour(p.surface));
    FillRect(dc, &client, background);
    DeleteObject(background);

    HPEN border = CreatePen(PS_SOLID, std::max(1, scaled(1, g_dpi)), colour(p.accent));
    HGDIOBJ oldPen = SelectObject(dc, border);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, 0, 0, w, h);

    CaptionGeometry g = layoutCaption(dc, g_view, w, g_dpi);
    g_buttons = g.buttons;

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, colour(p.ink));
    SelectObject(dc, fonts.title);
    DrawTextW(dc, g_view.title.c_str(), static_cast<int>(g_view.title.size()), &g.title, DT_WORDBREAK);

    SetTextColor(dc, colour(p.inkSoft));
    SelectObject(dc, fonts.small);
    DrawTextW(dc, g_view.position.c_str(), static_cast<int>(g_view.position.size()), &g.position,
              DT_RIGHT | DT_SINGLELINE);

    SetTextColor(dc, colour(p.ink));
    SelectObject(dc, fonts.body);
    DrawTextW(dc, g_view.body.c_str(), static_cast<int>(g_view.body.size()), &g.body, DT_WORDBREAK);

    const int radius = scaled(8, g_dpi);
    for (std::size_t i = 0; i < g.buttons.size(); ++i)
    {
        const Button &b = g.buttons[i];
        const bool hover = static_cast<int>(i) == g_hover;
        const ImVec4 &fill = b.primary ? (hover ? p.accentHover : p.accent) : (hover ? p.surfaceAlt : p.surface);
        HBRUSH brush = CreateSolidBrush(colour(fill));
        HPEN pen = CreatePen(PS_SOLID, std::max(1, scaled(1, g_dpi)), colour(b.primary ? p.accent : p.line));
        SelectObject(dc, brush);
        SelectObject(dc, pen);
        RoundRect(dc, b.rect.left, b.rect.top, b.rect.right, b.rect.bottom, radius, radius);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        SelectObject(dc, border);
        DeleteObject(brush);
        DeleteObject(pen);

        SetTextColor(dc, colour(b.primary ? p.accentInk : p.ink));
        RECT label = b.rect;
        DrawTextW(dc, b.label.c_str(), static_cast<int>(b.label.size()), &label,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(border);

    BitBlt(screen, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

int buttonAt(POINT pt)
{
    for (std::size_t i = 0; i < g_buttons.size(); ++i)
    {
        if (PtInRect(&g_buttons[i].rect, pt))
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// ── Window procedures ──────────────────────────────────────────────────
LRESULT CALLBACK dimProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_MOUSEACTIVATE:
        // The one line FR-004 rests on: pressing the dim never activates
        // anything, so a video in the background keeps its focus.
        return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        // Inert (FR-002): the dimmed rest of the screen does nothing.
        return 0; //-V1037
    case WM_SETCURSOR:
        SetCursor(LoadCursor(nullptr, IDC_ARROW));
        return TRUE;
    case WM_ERASEBKGND:
    {
        RECT r{};
        GetClientRect(hwnd, &r);
        FillRect(reinterpret_cast<HDC>(wParam), &r, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        return 1;
    }
    case WM_DPICHANGED:
        return 0; // placed by show(), never by the suggestion
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

LRESULT CALLBACK captionProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_PAINT:
        paintCaption(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1; // painted whole, double-buffered
    case WM_MOUSEMOVE:
    {
        const POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        const int hover = buttonAt(pt);
        if (hover != g_hover)
        {
            g_hover = hover;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&track);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_hover != -1)
        {
            g_hover = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
    {
        const POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        if (const int hit = buttonAt(pt); hit >= 0)
        {
            g_action.store(static_cast<int>(g_buttons[static_cast<std::size_t>(hit)].action));
        }
        return 0;
    }
    case WM_SETCURSOR:
    {
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        SetCursor(LoadCursor(nullptr, buttonAt(pt) >= 0 ? IDC_HAND : IDC_ARROW));
        return TRUE;
    }
    case WM_DPICHANGED:
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

bool ensureWindows()
{
    if (g_dim != nullptr && g_caption != nullptr)
    {
        return true;
    }
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW dimClass{};
    dimClass.cbSize = sizeof(dimClass);
    dimClass.lpfnWndProc = dimProc;
    dimClass.hInstance = instance;
    dimClass.lpszClassName = kDimClass;
    dimClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassExW(&dimClass); // fails harmlessly when already registered

    WNDCLASSEXW captionClass{};
    captionClass.cbSize = sizeof(captionClass);
    captionClass.lpfnWndProc = captionProc;
    captionClass.hInstance = instance;
    captionClass.lpszClassName = kCaptionClass;
    captionClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassExW(&captionClass);

    // The OCR popups' styles (ocr_overlay_window.cc): topmost, off the
    // taskbar, never activated. Proven not to take focus from a video.
    constexpr DWORD kExStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (g_dim == nullptr)
    {
        g_dim = CreateWindowExW(kExStyle | WS_EX_LAYERED, kDimClass, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                instance, nullptr);
        if (g_dim != nullptr)
        {
            SetLayeredWindowAttributes(g_dim, 0, kDimAlpha, LWA_ALPHA);
        }
    }
    if (g_caption == nullptr)
    {
        g_caption = CreateWindowExW(kExStyle, kCaptionClass,
                                    KaiwaUI::Text::wide(KaiwaUI::Text::tr("tour.window_title")).c_str(), WS_POPUP, 0, 0,
                                    1, 1, nullptr, nullptr, instance, nullptr);
    }
    if (g_dim == nullptr || g_caption == nullptr)
    {
        LOG_INFO("Focus tour: could not create its windows (error {})\n", GetLastError());
        return false;
    }
    return true;
}

bool sameText(const CaptionView &a, const CaptionView &b)
{
    return a.title == b.title && a.body == b.body && a.position == b.position && a.nextLabel == b.nextLabel &&
           a.skipLabel == b.skipLabel && a.leaveLabel == b.leaveLabel;
}
} // namespace

Tour::Size measureCaption(const CaptionView &view, int width, unsigned monitorDpi)
{
    HDC dc = CreateCompatibleDC(nullptr);
    const CaptionGeometry g = layoutCaption(dc, view, width, monitorDpi == 0 ? 96 : monitorDpi);
    DeleteDC(dc);
    return Tour::Size{width, g.height};
}

void show(const Tour::Rect &monitor, const std::optional<Tour::Rect> &hole, const Tour::Rect &caption,
          const CaptionView &view, unsigned monitorDpi, bool dim)
{
    if (!ensureWindows())
    {
        return;
    }
    const bool textChanged = !sameText(view, g_view) || monitorDpi != g_dpi;
    g_view = view;
    g_dpi = monitorDpi == 0 ? 96 : monitorDpi;

    bool moved = false;
    if (dim)
    {
        if (!g_dimShown || !(monitor == g_shownMonitor) || hole != g_shownHole)
        {
            // Region = the monitor minus the hole. Outside the region is not
            // part of the window at all, so input there reaches what is
            // underneath: the lit element (research R2).
            const int w = monitor.width();
            const int h = monitor.height();
            HRGN region = CreateRectRgn(0, 0, w, h);
            if (hole && !hole->empty())
            {
                const int r = scaled(kHoleRadius, g_dpi);
                HRGN cut = CreateRoundRectRgn(hole->left - monitor.left, hole->top - monitor.top,
                                              hole->right - monitor.left + 1, hole->bottom - monitor.top + 1, r, r);
                CombineRgn(region, region, cut, RGN_DIFF);
                DeleteObject(cut);
            }
            SetWindowPos(g_dim, HWND_TOPMOST, monitor.left, monitor.top, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            SetWindowRgn(g_dim, region, TRUE); // the window owns the region from here
            g_shownMonitor = monitor;
            g_shownHole = hole;
            g_dimShown = true;
            moved = true;
        }
    }
    else if (g_dimShown)
    {
        ShowWindow(g_dim, SW_HIDE);
        g_dimShown = false;
    }

    if (moved || !(caption == g_shownCaption) || !IsWindowVisible(g_caption))
    {
        // After the dim, so the caption is above it.
        SetWindowPos(g_caption, HWND_TOPMOST, caption.left, caption.top, caption.width(), caption.height(),
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        g_shownCaption = caption;
        InvalidateRect(g_caption, nullptr, FALSE);
    }
    else if (textChanged)
    {
        g_hover = -1;
        InvalidateRect(g_caption, nullptr, FALSE);
    }
}

void refreshText()
{
    if (g_caption != nullptr)
    {
        SetWindowTextW(g_caption, KaiwaUI::Text::wide(KaiwaUI::Text::tr("tour.window_title")).c_str());
    }
}

void hide()
{
    if (g_dim != nullptr)
    {
        ShowWindow(g_dim, SW_HIDE);
    }
    if (g_caption != nullptr)
    {
        ShowWindow(g_caption, SW_HIDE);
    }
    g_dimShown = false;
    g_shownHole.reset();
    g_shownMonitor = {};
    g_shownCaption = {};
    g_hover = -1;
}

void raise()
{
    constexpr UINT kFlags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    if (g_dimShown && g_dim != nullptr)
    {
        SetWindowPos(g_dim, HWND_TOPMOST, 0, 0, 0, 0, kFlags);
    }
    if (g_caption != nullptr && IsWindowVisible(g_caption))
    {
        SetWindowPos(g_caption, HWND_TOPMOST, 0, 0, 0, 0, kFlags);
    }
}

Action takeAction()
{
    return static_cast<Action>(g_action.exchange(static_cast<int>(Action::None)));
}

void shutdown()
{
    for (HWND *window : {&g_dim, &g_caption})
    {
        if (*window != nullptr)
        {
            DestroyWindow(*window);
            *window = nullptr;
        }
    }
    for (HFONT font : {g_fonts.title, g_fonts.body, g_fonts.small})
    {
        if (font != nullptr)
        {
            DeleteObject(font);
        }
    }
    g_fonts = {};
}

} // namespace FocusLayer
