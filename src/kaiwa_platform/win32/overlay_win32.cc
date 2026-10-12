/// @file overlay_win32.cc
/// @brief Windows over other applications, on Windows: extended styles,
/// topmost, and per-region click-through - moved from kaiwa_app's
/// popup_host_window.cc, watch_window.cc, word_info_window.cc and tray.cc
/// (spec 026 T016).
///
/// Click-through, as spec 025 research R3 found it: WS_EX_TRANSPARENT on a
/// layered window is the only pass-through Windows gives across processes
/// (HTTRANSPARENT from WM_NCHITTEST reaches only windows of the same
/// thread, so the video under a popup would never get its clicks). The bit
/// is flipped each frame against the global pointer, and a subclassed hit
/// test answers for the frame in between - and for the card, the same
/// thread's window, the one place HTTRANSPARENT works.

#include "kaiwa/platform/overlay.hh"
#include "win32_internal.hh"

#include <cstdint>
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <unordered_map>

namespace Kaiwa::Platform::Overlay
{

namespace
{
struct Region
{
    std::vector<Rect> rects; ///< window pixels
    bool passThrough = true; ///< WS_EX_TRANSPARENT is set
};

std::unordered_map<HWND, Region> g_regions;

HWND handle(GLFWwindow *window)
{
    return window != nullptr ? glfwGetWin32Window(window) : nullptr;
}

bool inside(const Region &region, int32_t x, int32_t y)
{
    return std::any_of(region.rects.begin(), region.rects.end(),
                       [&](const Rect &r) { return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height; });
}

/// @p screen in @p hwnd's window pixels.
POINT toWindow(HWND hwnd, POINT screen)
{
    ScreenToClient(hwnd, &screen);
    return screen;
}

void setPassThrough(HWND hwnd, Region &region, bool on)
{
    if (on == region.passThrough)
    {
        return;
    }
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, on ? (style | WS_EX_TRANSPARENT) : (style & ~WS_EX_TRANSPARENT));
    region.passThrough = on;
}

/// Above GLFW's own procedure. The pass-through bit follows the pointer a
/// frame late; this answers for the frame between.
LRESULT CALLBACK hitTestProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
    if (msg == WM_NCHITTEST)
    {
        const auto found = g_regions.find(hwnd);
        if (found != g_regions.end())
        {
            const POINT at = toWindow(hwnd, POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)});
            if (!inside(found->second, at.x, at.y))
            {
                return HTTRANSPARENT;
            }
        }
    }
    if (msg == WM_MOUSEACTIVATE)
    {
        // Never the active window: a click on a word must not take the
        // keyboard from the video or the page the capture came from.
        return MA_NOACTIVATE;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}
/// Selection takes mouse input while leaving the source application active.
LRESULT CALLBACK noActivateProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
    if (msg == WM_MOUSEACTIVATE)
    {
        return MA_NOACTIVATE;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}
} // namespace

void configure(GLFWwindow *window, const Style &style)
{
    HWND hwnd = handle(window);
    if (hwnd == nullptr)
    {
        return;
    }
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    ex |= style.noActivate ? WS_EX_NOACTIVATE : 0;
    ex |= style.toolWindow ? WS_EX_TOOLWINDOW : 0;
    ex |= style.topmost ? WS_EX_TOPMOST : 0;
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
    setNoActivate(window, style.noActivate);
}

void keepOffTaskbar(GLFWwindow *window)
{
    // An owned window gets no taskbar button - unless it is WS_EX_APPWINDOW,
    // which GLFW gives every window it creates, and which put the button
    // back the first time the window was shown. The owner is the tray's
    // hidden window, which is never shown. WS_EX_TOOLWINDOW would do the
    // same but shrink the title bar Settings wears and drop Alt+Tab.
    HWND hwnd = handle(window);
    HWND owner = Win32::messageWindow();
    if (hwnd != nullptr && owner != nullptr)
    {
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~static_cast<LONG_PTR>(WS_EX_APPWINDOW));
    }
}

void setNoActivate(GLFWwindow *window, bool on)
{
    HWND hwnd = handle(window);
    if (hwnd == nullptr)
    {
        return;
    }
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
                      on ? (ex | WS_EX_NOACTIVATE) : (ex & ~static_cast<LONG_PTR>(WS_EX_NOACTIVATE)));
    if (on)
    {
        SetWindowSubclass(hwnd, noActivateProc, 2, 0);
    }
    else
    {
        RemoveWindowSubclass(hwnd, noActivateProc, 2);
    }
}

bool excludeFromCapture(GLFWwindow *window, bool exclude)
{
    const HWND hwnd = handle(window);
    return hwnd != nullptr && SetWindowDisplayAffinity(hwnd, exclude ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE) != FALSE;
}

void setInputRegion(GLFWwindow *window, const std::vector<Rect> &rects)
{
    HWND hwnd = handle(window);
    if (hwnd == nullptr)
    {
        return;
    }
    auto found = g_regions.find(hwnd);
    if (found == g_regions.end())
    {
        // Layered and pass-through from the start, exactly as
        // glfwSetWindowAttrib(GLFW_MOUSE_PASSTHROUGH) makes a window; after
        // this only WS_EX_TRANSPARENT is ever changed.
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_LAYERED | WS_EX_TRANSPARENT);
        SetLayeredWindowAttributes(hwnd, 0, 0, 0);
        SetWindowSubclass(hwnd, hitTestProc, 1, 0);
        found = g_regions.emplace(hwnd, Region{}).first;
    }
    found->second.rects = rects;
    if (rects.empty())
    {
        setPassThrough(hwnd, found->second, true);
    }
}

void updateInputRegion(GLFWwindow *window)
{
    HWND hwnd = handle(window);
    const auto found = g_regions.find(hwnd);
    if (found == g_regions.end())
    {
        return;
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    const POINT at = toWindow(hwnd, cursor);
    setPassThrough(hwnd, found->second, !inside(found->second, at.x, at.y));
}

void raise(GLFWwindow *window)
{
    if (HWND hwnd = handle(window); hwnd != nullptr)
    {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void show(GLFWwindow *window)
{
    if (HWND hwnd = handle(window); hwnd != nullptr)
    {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

void hide(GLFWwindow *window)
{
    if (HWND hwnd = handle(window); hwnd != nullptr)
    {
        ShowWindow(hwnd, SW_HIDE);
    }
}

bool isForeground(GLFWwindow *window)
{
    HWND hwnd = handle(window);
    return hwnd != nullptr && GetForegroundWindow() == hwnd;
}

bool framed(GLFWwindow *window)
{
    HWND hwnd = handle(window);
    if (hwnd == nullptr)
    {
        return false;
    }
    const LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
    return (style & WS_CAPTION) != 0 && (style & WS_THICKFRAME) != 0;
}

} // namespace Kaiwa::Platform::Overlay
