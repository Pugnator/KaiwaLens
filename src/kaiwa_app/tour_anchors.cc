/**
 * @file tour_anchors.cc
 * @brief Where the things the focus tour points at are. See the header.
 */

#include "tour_anchors.hpp"

#include "kaiwa_app.hpp"

#include "imgui.h"
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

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

HWND hostWindow()
{
    return overlayWindow != nullptr ? glfwGetWin32Window(overlayWindow) : nullptr;
}

Tour::Rect toRect(const RECT &r)
{
    return Tour::Rect{r.left, r.top, r.right, r.bottom};
}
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
    HWND host = hostWindow();
    if (host == nullptr)
    {
        return;
    }
    // Without viewports, ImGui's "screen" is the host's client area. The
    // process is per-monitor DPI aware (research R3), so those are the
    // same physical pixels ClientToScreen works in: one conversion, no
    // scaling.
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    POINT topLeft{static_cast<LONG>(min.x), static_cast<LONG>(min.y)};
    POINT bottomRight{static_cast<LONG>(max.x), static_cast<LONG>(max.y)};
    ClientToScreen(host, &topLeft);
    ClientToScreen(host, &bottomRight);
    report(name, Tour::Rect{topLeft.x, topLeft.y, bottomRight.x, bottomRight.y});
}

void reportHostWindow(std::string_view name)
{
    HWND host = hostWindow();
    RECT r{};
    if (host != nullptr && IsWindowVisible(host) && GetWindowRect(host, &r))
    {
        report(name, toRect(r));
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
