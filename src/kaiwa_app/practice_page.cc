/**
 * @file practice_page.cc
 * @brief Somewhere to practise reading. See the header.
 *
 * An ordinary window with a title bar, drawn with ImGui on every system
 * (spec 026 T080, research R9); until then it was a native Windows window
 * painted with GDI in Yu Gothic UI. The layout is the GDI page's: a
 * 40-pixel margin, the Japanese at 34 with 22 between lines, the footnote
 * at 13 anchored to the foot, all scaled with the monitor. The type is the
 * app's own Japanese font, the one the popups and the card use.
 */

#include "practice_page.hpp"

#include "host_window.hpp"
#include "kaiwa_theme.hpp"
#include "tour_anchors.hpp"
#include "tour_script.hpp"
#include "ui_text.hpp"

#include "kaiwa/platform/display.hpp"
#include "metrics/profiler.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cfloat>

namespace PracticePage
{

namespace
{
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
 * UTF-8 escapes generated from the text above, never typed by hand
 * (constitution, Line endings).
 */
constexpr std::array<const char *, 3> kLines = {
    // 日本語を勉強しています。
    "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x82\x92\xE5\x8B\x89\xE5\xBC\xB7\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x84\xE3"
    "\x81\xBE\xE3\x81\x99\xE3\x80\x82",
    // 橋の上で箸を落としました。
    "\xE6\xA9\x8B\xE3\x81\xAE\xE4\xB8\x8A\xE3\x81\xA7\xE7\xAE\xB8\xE3\x82\x92\xE8\x90\xBD\xE3\x81\xA8\xE3\x81\x97\xE3"
    "\x81\xBE\xE3\x81\x97\xE3\x81\x9F\xE3\x80\x82",
    // ありがとうございます。
    "\xE3\x81\x82\xE3\x82\x8A\xE3\x81\x8C\xE3\x81\xA8\xE3\x81\x86\xE3\x81\x94\xE3\x81\x96\xE3\x81\x84\xE3\x81\xBE\xE3"
    "\x81\x99\xE3\x80\x82",
};

KaiwaUI::HostWindow g_host({"KaiwaLens practice", /*ordinary=*/true, /*clickThrough=*/false});
bool g_providerRegistered = false;

ImU32 colour(const ImVec4 &c)
{
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, 1.0f));
}

void draw()
{
    const KaiwaPalette &p = kaiwaTheme();
    ImFont *font = g_host.font();
    ImDrawList *list = ImGui::GetBackgroundDrawList();
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float s = g_host.scale();

    const float margin = 40.0f * s;
    const float big = 34.0f * s;
    const float lineGap = 22.0f * s;
    float y = margin;
    for (const char *line : kLines)
    {
        list->AddText(font, big, ImVec2(margin, y), colour(p.ink), line);
        y += font->CalcTextSizeA(big, FLT_MAX, 0.0f, line).y + lineGap;
    }

    // Wrapped and anchored to the foot: one line in English, possibly two in
    // a longer language (spec 024, FR-009). Apart from the Japanese, so a
    // box drawn around the Japanese does not catch English with it.
    const float small = 13.0f * s;
    const float wrap = (std::max)(1.0f, size.x - 2 * margin);
    const char *footnote = KaiwaUI::Text::tr("practice.footnote");
    const ImVec2 foot = font->CalcTextSizeA(small, FLT_MAX, wrap, footnote);
    list->AddText(font, small, ImVec2(margin, size.y - 12.0f * s - foot.y), colour(p.inkSoft), footnote, nullptr, wrap);
}

std::optional<Tour::Rect> where()
{
    if (!g_host.visible() || g_host.minimised())
    {
        return std::nullopt;
    }
    const Kaiwa::Platform::Rect r = Kaiwa::Platform::Display::windowRect(g_host.window());
    if (r.width <= 0 || r.height <= 0)
    {
        return std::nullopt;
    }
    return Tour::Rect{r.x, r.y, r.x + r.width, r.y + r.height};
}
} // namespace

void open()
{
    RECORD_CALL();
    if (!g_host.create())
    {
        return;
    }
    g_host.setTitle(KaiwaUI::Text::tr("practice.title"));
    if (!g_providerRegistered)
    {
        TourAnchors::provide(std::string(Tour::Anchor::PracticePage), where);
        g_providerRegistered = true;
    }

    if (!g_host.visible() || g_host.minimised())
    {
        // Centred on the monitor under the pointer, sized for that monitor's
        // scaling: the learner is looking where their pointer is.
        GLFWmonitor *monitor = Kaiwa::Platform::Display::monitorAtPointer();
        if (monitor == nullptr)
        {
            monitor = glfwGetPrimaryMonitor();
        }
        int wx = 0;
        int wy = 0;
        int ww = 1280;
        int wh = 720;
        if (monitor != nullptr)
        {
            glfwGetMonitorWorkarea(monitor, &wx, &wy, &ww, &wh);
        }
        const float s = monitor != nullptr ? Kaiwa::Platform::Display::scale(monitor) : 1.0f;
        const int w = (std::min)(static_cast<int>(760 * s), ww);
        const int h = (std::min)(static_cast<int>(400 * s), wh);
        g_host.place(wx + (ww - w) / 2, wy + (wh - h) / 3, w, h);
    }
    // In front of whatever else is open, so the hole the tour cuts over it
    // shows the page and not a browser that happened to be on top.
    g_host.show();
}

bool isOpen()
{
    return where().has_value();
}

void close()
{
    RECORD_CALL();
    g_host.hide();
}

void refreshText()
{
    RECORD_CALL();
    // The footnote is looked up when drawn.
    g_host.setTitle(KaiwaUI::Text::tr("practice.title"));
}

void frame()
{
    RECORD_CALL();
    if (g_host.takeCloseRequest())
    {
        // Hidden, not destroyed: reopening is instant and keeps its place.
        g_host.hide();
        return;
    }
    if (g_host.visible() && !g_host.minimised())
    {
        g_host.frame(draw, kaiwaTheme().surface);
    }
}

void shutdown()
{
    RECORD_CALL();
    g_host.destroy();
}

} // namespace PracticePage
