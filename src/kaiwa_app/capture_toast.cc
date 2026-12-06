/**
 * @file capture_toast.cc
 * @brief The small note above a capture. See the header.
 */

#include "capture_toast.hh"

#include "host_window.hh"

#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/overlay.hh"
#include "metrics/profiler.hh"

#include <cstdint>
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <optional>

namespace CaptureToast
{
namespace
{
KaiwaUI::HostWindow g_host({"KaiwaLens capture status", /*ordinary=*/false, /*clickThrough=*/true});
std::string g_text;
bool g_error = false;
float g_scale = 1.0f;
/// Drawn once per change: a window that is not drawn again keeps what it
/// showed.
bool g_dirty = false;
/// When it hides itself; unset while the caller owns its lifetime.
std::optional<std::chrono::steady_clock::time_point> g_expires;

// The GDI toast's own sizes and colours, kept for the side-by-side
// judgement (spec 026 T082): 34 pixels tall, at least 260 wide, 12 pixels
// of margin each side, 88% opaque.
constexpr float kHeight = 34.0f;
constexpr float kMinWidth = 260.0f;
constexpr float kMargin = 12.0f;
constexpr float kTextSize = 15.0f;
constexpr float kAlpha = 225.0f / 255.0f;

ImU32 rgba(int32_t r, int32_t g, int32_t b, float a = 1.0f)
{
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f, a));
}
} // namespace

void show(const std::string &text, bool error, int32_t x, int32_t y, float seconds)
{
    RECORD_CALL();
    if (!g_host.create())
    {
        return;
    }
    g_text = text;
    g_error = error;
    g_scale = Kaiwa::Platform::Display::scale(Kaiwa::Platform::Display::monitorAtPointer());
    if (g_scale <= 0.0f)
    {
        g_scale = 1.0f;
    }

    // As wide as the text needs: the messages come from the lookup, and a
    // translation is often longer than the English (spec 024, FR-009).
    float textWidth = 0.0f;
    g_host.withContext(
        [&] { textWidth = g_host.font()->CalcTextSizeA(kTextSize * g_scale, FLT_MAX, 0.0f, g_text.c_str()).x; });
    const int32_t width =
        static_cast<int32_t>(std::lround((std::max)(kMinWidth * g_scale, textWidth + 2 * kMargin * g_scale)));
    const int32_t height = static_cast<int32_t>(std::lround(kHeight * g_scale));
    g_host.place(x, y, width, height);
    g_host.setInputRegion({}); // every click reaches what is below
    g_host.show();
    g_dirty = true;
    g_expires.reset();
    if (seconds > 0.0f)
    {
        g_expires = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::lround(seconds * 1000.0f));
    }
}

void hide()
{
    RECORD_CALL();
    g_expires.reset();
    g_host.hide();
}

void hideIf(const std::string &text)
{
    if (g_host.visible() && g_text == text)
    {
        hide();
    }
}

bool visible()
{
    return g_host.visible();
}

Snapshot snapshot()
{
    RECORD_CALL();
    Snapshot s;
    s.shown = g_host.visible();
    if (s.shown)
    {
        const Kaiwa::Platform::Rect r = Kaiwa::Platform::Display::windowRect(g_host.window());
        s.width = r.width;
        s.height = r.height;
        s.tookFocus = Kaiwa::Platform::Overlay::isForeground(g_host.window());
        s.text = g_text;
    }
    return s;
}

void frame()
{
    RECORD_CALL();
    g_host.followPointer();
    if (g_expires && g_host.visible() && std::chrono::steady_clock::now() >= *g_expires)
    {
        hide();
    }
    if (!g_dirty || !g_host.visible())
    {
        return;
    }
    g_dirty = false;
    g_host.frame(
        [&]
        {
            ImDrawList *draw = ImGui::GetBackgroundDrawList();
            const ImVec2 size = ImGui::GetIO().DisplaySize;
            draw->AddRectFilled(ImVec2(0, 0), size, g_error ? rgba(120, 30, 30, kAlpha) : rgba(25, 25, 25, kAlpha),
                                3.0f * g_scale);
            const float px = kTextSize * g_scale;
            const ImVec2 text = g_host.font()->CalcTextSizeA(px, FLT_MAX, 0.0f, g_text.c_str());
            draw->AddText(g_host.font(), px, ImVec2((size.x - text.x) * 0.5f, (size.y - text.y) * 0.5f),
                          g_error ? rgba(255, 200, 200) : rgba(230, 230, 230), g_text.c_str());
        },
        ImVec4(0, 0, 0, 0));
}

void shutdown()
{
    RECORD_CALL();
    g_host.destroy();
}

} // namespace CaptureToast
