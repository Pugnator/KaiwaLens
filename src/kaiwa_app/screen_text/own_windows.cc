/// @file own_windows.cc
/// @brief Spec 067 T011.

#include "screen_text/own_windows.hh"

#include "host_window.hh"
#include "kaiwa/platform/display.hh"
#include "kaiwa_app.hh"
#include "popup_host_window.hh"
#include "screen_text/lens.hh"
#include "screen_text/session.hh"
#include "watch_band.hh"

#include <GLFW/glfw3.h>

#include <cstdint>
#include <optional>

namespace Kaiwa::ScreenText::OwnWindows
{

namespace
{
using Kaiwa::Platform::Rect;

void addIfVisible(std::vector<Rect> &out, GLFWwindow *window)
{
    // A window at zero opacity shows nothing: the card's window stays shown at
    // the card's size once closed (Idle makes it transparent, main.cc), and
    // counted, it hid that part of the page from the cache and from hovering
    // for the rest of the session (found 2026-11-29, decision log 026).
    if (window == nullptr || !Platform::Display::isVisible(window) || glfwGetWindowOpacity(window) <= 0.0f)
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
std::optional<KaiwaUI::Watch::BandReading> g_lastBand;

bool sameBand(const std::optional<KaiwaUI::Watch::BandReading> &a, const std::optional<KaiwaUI::Watch::BandReading> &b)
{
    if (a.has_value() != b.has_value())
    {
        return false;
    }
    if (!a)
    {
        return true;
    }
    if (!(a->band == b->band) || a->lines.size() != b->lines.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a->lines.size(); ++i)
    {
        const auto &x = a->lines[i];
        const auto &y = b->lines[i];
        if (!(x.box == y.box) || x.text != y.text || x.vertical != y.vertical)
        {
            return false;
        }
    }
    return true;
}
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
    const bool fresh = !g_wasOn; // a session that just began knows nothing yet
    g_wasOn = true;
    const std::vector<Rect> now = visible();
    if (fresh || now != g_last)
    {
        g_last = now;
        session.setMasked(now);
    }

    // Watch's band is Watch's (FR-021): handed over each time it or what
    // Watch shows in it changes, and taken back when Watch stops.
    std::optional<KaiwaUI::Watch::BandReading> band = KaiwaUI::Watch::bandReading();
    if (fresh || !sameBand(band, g_lastBand))
    {
        std::vector<CacheLine> lines;
        if (band)
        {
            for (const KaiwaUI::Watch::BandLine &l : band->lines)
            {
                CacheLine line;
                line.bounds = l.box;
                line.polygon = {{{l.box.x, l.box.y},
                                 {l.box.x + l.box.width, l.box.y},
                                 {l.box.x + l.box.width, l.box.y + l.box.height},
                                 {l.box.x, l.box.y + l.box.height}}};
                line.text = l.text;
                line.vertical = l.vertical;
                line.confidence = 1.0f;
                lines.push_back(std::move(line));
            }
        }
        session.setWatchBand(band ? std::optional<Rect>(band->band) : std::nullopt, std::move(lines));
        g_lastBand = std::move(band);
    }
}

} // namespace Kaiwa::ScreenText::OwnWindows
