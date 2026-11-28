/// @file badge.cc
/// @brief Spec 067 T052.

#include "screen_text/badge.hh"

#include "host_window.hh"
#include "kaiwa/platform/display.hh"
#include "screen_text/session.hh"
#include "ui_text.hh"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <string>

namespace Kaiwa::ScreenText::Badge
{

namespace
{
KaiwaUI::HostWindow g_host({"KaiwaLens Auto Text Tracking", /*ordinary=*/false, /*clickThrough=*/true});
Platform::Rect g_placedOn; ///< the monitor the badge sits on now
std::string g_text;        ///< what it says
bool g_dirty = false;

constexpr float kHeight = 26.0f;
constexpr float kMargin = 12.0f; ///< from the corner of the monitor
constexpr float kPad = 10.0f;
constexpr float kTextSize = 13.0f;
constexpr float kAlpha = 215.0f / 255.0f;

ImU32 rgba(int32_t r, int32_t g, int32_t b, float a = 1.0f)
{
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f, a));
}

/// The work area of the monitor under the pointer, in desktop units.
Platform::Rect pointerMonitor()
{
    GLFWmonitor *m = Platform::Display::monitorAtPointer();
    int32_t x = 0, y = 0, w = 0, h = 0;
    if (m != nullptr)
    {
        glfwGetMonitorWorkarea(m, &x, &y, &w, &h);
    }
    return {x, y, w, h};
}
} // namespace

void update()
{
    const auto &session = Session::get();
    const bool reading = session.state() == SessionState::Reading;
    // The pointer on a monitor the learner did not share (Wayland): said on
    // that monitor, with what to do, since the badge takes no hover.
    const bool notShared = reading && session.notShared();
    const Platform::Rect monitor = !reading ? Platform::Rect{} : notShared ? pointerMonitor() : session.monitor();
    const std::string text =
        notShared ? KaiwaUI::Text::fill("screen_text.not_shared", {{"mode", KaiwaUI::Text::tr("screen_text.name")}})
                  : std::string(KaiwaUI::Text::tr("screen_text.name"));
    if (monitor.empty())
    {
        if (g_host.visible())
        {
            g_host.hide();
        }
        g_placedOn = Platform::Rect{};
        return;
    }
    if (g_host.visible() && monitor == g_placedOn && text == g_text)
    {
        return;
    }
    if (!g_host.create())
    {
        return;
    }
    g_text = text;
    float scale = Platform::Display::scale(Platform::Display::monitorAtPointer());
    if (scale <= 0.0f)
    {
        scale = 1.0f;
    }
    float textWidth = 0.0f;
    g_host.withContext([&]
                       { textWidth = g_host.font()->CalcTextSizeA(kTextSize * scale, FLT_MAX, 0.0f, text.c_str()).x; });
    const int32_t width = static_cast<int32_t>(std::lround(textWidth + 2 * kPad * scale));
    const int32_t height = static_cast<int32_t>(std::lround(kHeight * scale));
    const int32_t margin = static_cast<int32_t>(std::lround(kMargin * scale));
    g_host.place(monitor.x + monitor.width - width - margin, monitor.y + margin, width, height);
    g_host.setInputRegion({}); // every click reaches what is below
    g_host.show();
    g_placedOn = monitor;
    g_dirty = true;
}

void frame()
{
    g_host.followPointer();
    if (!g_dirty || !g_host.visible())
    {
        return;
    }
    g_dirty = false;
    const std::string &text = g_text;
    g_host.frame(
        [&]
        {
            ImDrawList *draw = ImGui::GetBackgroundDrawList();
            const ImVec2 size = ImGui::GetIO().DisplaySize;
            const float px = size.y * (kTextSize / kHeight);
            draw->AddRectFilled(ImVec2(0, 0), size, rgba(25, 25, 25, kAlpha), size.y * 0.25f);
            const ImVec2 label = g_host.font()->CalcTextSizeA(px, FLT_MAX, 0.0f, text.c_str());
            draw->AddText(g_host.font(), px, ImVec2((size.x - label.x) * 0.5f, (size.y - label.y) * 0.5f),
                          rgba(230, 230, 230), text.c_str());
        },
        ImVec4(0, 0, 0, 0));
}

bool shown()
{
    return g_host.visible();
}

std::string shownText()
{
    return g_host.visible() ? g_text : std::string();
}

void shutdown()
{
    g_host.destroy();
}

} // namespace Kaiwa::ScreenText::Badge
