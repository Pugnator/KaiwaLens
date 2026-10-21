/// @file own_windows.cc
/// @brief Spec 067 T011.

#include "screen_text/own_windows.hh"

#include "host_window.hh"
#include "kaiwa/platform/display.hh"
#include "kaiwa_app.hh"
#include "popup_host_window.hh"
#include "screen_text/lens.hh"
#include "screen_text/session.hh"

#include <GLFW/glfw3.h>

#include <cstdint>

namespace Kaiwa::ScreenText::OwnWindows
{

namespace
{
using Kaiwa::Platform::Rect;

void addIfVisible(std::vector<Rect> &out, GLFWwindow *window)
{
    if (window == nullptr || !Platform::Display::isVisible(window))
    {
        return;
    }
    const Rect r = Platform::Display::windowRect(window);
    if (!r.empty())
    {
        out.push_back(r);
    }
}

std::vector<Rect> g_last;
bool g_wasOn = false;
} // namespace

std::vector<Rect> visible()
{
    std::vector<Rect> out;
    addIfVisible(out, overlayWindow);
    addIfVisible(out, KaiwaUI::PopupHost::window());
    for (const KaiwaUI::HostWindow *host : KaiwaUI::HostWindow::existing())
    {
        // Lens Mode's window covers the whole monitor: masked, it would hide
        // every change from the cache. It is left out of the capture by
        // identity instead (spec 068 R2).
        if (host->window() != nullptr && host->window() == Lens::window())
        {
            continue;
        }
        addIfVisible(out, host->window());
    }
    return out;
}

void update()
{
    auto &session = Session::get();
    if (!session.on())
    {
        g_wasOn = false;
        return;
    }
    const std::vector<Rect> now = visible();
    if (!g_wasOn || now != g_last)
    {
        g_wasOn = true;
        g_last = now;
        session.setMasked(now);
    }
}

} // namespace Kaiwa::ScreenText::OwnWindows
