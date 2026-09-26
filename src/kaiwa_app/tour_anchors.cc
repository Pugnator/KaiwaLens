/**
 * @file tour_anchors.cc
 * @brief Where the things the focus tour points at are. See the header.
 */

#include "tour_anchors.hpp"

#include "kaiwa_app.hpp"

#include "imgui.h"
#include <GLFW/glfw3.h>
#include "kaiwa/platform/display.hpp"

#include <map>

namespace TourAnchors
{

namespace
{
struct Reported
{
    Tour::Rect rect;
    unsigned long long frame = 0;
};

unsigned long long g_frame = 1;
std::map<std::string, Reported, std::less<>> g_reported;
std::map<std::string, Provider, std::less<>> g_providers;

} // namespace

void beginFrame()
{
    ++g_frame;
}

void report(std::string_view name, const Tour::Rect &screen)
{
    auto it = g_reported.find(name);
    if (it == g_reported.end())
    {
        it = g_reported.emplace(std::string(name), Reported{}).first;
    }
    it->second = Reported{screen, g_frame};
}

void reportLastImGuiItem(std::string_view name)
{
    if (overlayWindow == nullptr)
    {
        return;
    }
    // Without viewports, ImGui's "screen" is the host's client area: one
    // conversion to the desktop, no scaling (research R3).
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const auto [left, top] =
        Kaiwa::Platform::Display::clientToDesktop(overlayWindow, static_cast<int>(min.x), static_cast<int>(min.y));
    const auto [right, bottom] =
        Kaiwa::Platform::Display::clientToDesktop(overlayWindow, static_cast<int>(max.x), static_cast<int>(max.y));
    report(name, Tour::Rect{left, top, right, bottom});
}

void reportHostWindow(std::string_view name)
{
    if (overlayWindow != nullptr && Kaiwa::Platform::Display::isVisible(overlayWindow))
    {
        const Kaiwa::Platform::Rect r = Kaiwa::Platform::Display::windowRect(overlayWindow);
        if (!r.empty())
        {
            report(name, Tour::Rect{r.x, r.y, r.x + r.width, r.y + r.height});
        }
    }
}

void provide(std::string name, Provider provider)
{
    g_providers[std::move(name)] = std::move(provider);
}

std::optional<Tour::Rect> find(std::string_view name)
{
    if (const auto it = g_reported.find(name); it != g_reported.end() && it->second.frame == g_frame)
    {
        return it->second.rect;
    }
    if (const auto it = g_providers.find(name); it != g_providers.end() && it->second)
    {
        auto rect = it->second();
        if (rect && !rect->empty())
        {
            return rect;
        }
    }
    return std::nullopt;
}

} // namespace TourAnchors
