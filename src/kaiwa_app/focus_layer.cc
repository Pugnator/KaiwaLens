/**
 * @file focus_layer.cc
 * @brief What the focus tour draws (spec 023). See the header.
 *
 * The geometry is the GDI caption's, number for number, so the owner's
 * side-by-side judgement (spec 026 T082) compares drawing and not layout:
 * 18-pixel padding, 10-pixel gaps, the title at 18, the body at 15 and
 * "Step 2 of 6" at 12, buttons 32 tall, all at 100% and scaled with the
 * monitor. The type is the app's own font rather than Segoe UI.
 */

#include "focus_layer.hpp"

#include "host_window.hpp"
#include "kaiwa_theme.hpp"
#include "ui_text.hpp"

#include "kaiwa/platform/overlay.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <vector>

namespace FocusLayer
{

namespace
{
/// How dark the dim is. [H] - dark enough that the lit element is plainly
/// the thing to look at, light enough that the learner can still see what
/// the rest of their screen was. 150 of 255, as the GDI dim had it.
constexpr float kDimAlpha = 150.0f / 255.0f;
/// The hole's corner radius at 100%: GDI's round-rect region was given a
/// 12-pixel ellipse, which is a 6-pixel radius.
constexpr float kHoleRadius = 6.0f;

KaiwaUI::HostWindow g_dim({"KaiwaLens tour dim", /*ordinary=*/false, /*clickThrough=*/true});
KaiwaUI::HostWindow g_caption({"KaiwaLens tour", /*ordinary=*/false, /*clickThrough=*/false});

CaptionView g_view;
unsigned g_dpi = 96;
std::atomic<int> g_action{static_cast<int>(Action::None)};

// What is on screen now, so an unchanged step costs nothing.
Tour::Rect g_shownMonitor;
std::optional<Tour::Rect> g_shownHole;
Tour::Rect g_shownCaption;
bool g_dimShown = false;
bool g_captionShown = false;
/// The dim is drawn once per change of its hole: a window that is not drawn
/// again keeps what it showed.
bool g_dimDirty = false;

float at(float base, unsigned dpi)
{
    return base * static_cast<float>(dpi) / 96.0f;
}

ImU32 colour(const ImVec4 &c)
{
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, 1.0f));
}

// ── The caption's geometry, shared by measuring and drawing ────────────
struct Button
{
    ImVec2 min;
    ImVec2 max;
    Action action = Action::None;
    std::string label;
    bool primary = false;
};

struct CaptionGeometry
{
    float titleSize = 0;
    float bodySize = 0;
    float smallSize = 0;
    ImVec2 title;
    float titleWrap = 0;
    ImVec2 position;
    ImVec2 body;
    float bodyWrap = 0;
    std::vector<Button> buttons;
    float height = 0;
};

float wrappedHeight(ImFont *font, float size, const std::string &text, float wrap)
{
    if (text.empty() || wrap <= 0.0f)
    {
        return 0.0f;
    }
    return font->CalcTextSizeA(size, FLT_MAX, wrap, text.c_str()).y;
}

CaptionGeometry layoutCaption(ImFont *font, const CaptionView &view, float width, unsigned dpi)
{
    CaptionGeometry g;
    g.titleSize = at(18, dpi);
    g.bodySize = at(15, dpi);
    g.smallSize = at(12, dpi);
    const float pad = at(18, dpi);
    const float gap = at(10, dpi);
    const float inner = width - 2 * pad;
    float y = pad;

    // "Step 2 of 6", top right, beside the title.
    const float positionWidth =
        view.position.empty() ? 0.0f : font->CalcTextSizeA(g.smallSize, FLT_MAX, 0.0f, view.position.c_str()).x;
    g.titleWrap = (std::max)(1.0f, inner - (positionWidth > 0 ? positionWidth + gap : 0.0f));
    const float titleH = wrappedHeight(font, g.titleSize, view.title, g.titleWrap);
    g.title = ImVec2(pad, y);
    g.position = ImVec2(width - pad - positionWidth, y);
    y += titleH + (titleH > 0 ? gap : 0.0f);

    g.bodyWrap = inner;
    const float bodyH = wrappedHeight(font, g.bodySize, view.body, g.bodyWrap);
    g.body = ImVec2(pad, y);
    y += bodyH + gap;

    // Buttons, right-aligned: Leave, Skip, then the primary Next.
    const float buttonH = at(32, dpi);
    const float buttonPad = at(14, dpi);
    const float buttonGap = at(8, dpi);
    struct Want
    {
        const std::string *label;
        Action action;
        bool primary;
    };
    const Want wants[] = {
        {&view.leaveLabel, Action::Leave, false},
        {&view.skipLabel, Action::Skip, false},
        {&view.nextLabel, Action::Next, true},
    };
    float x = width - pad;
    for (auto it = std::rbegin(wants); it != std::rend(wants); ++it)
    {
        if (it->label->empty())
        {
            continue;
        }
        const float w = font->CalcTextSizeA(g.bodySize, FLT_MAX, 0.0f, it->label->c_str()).x + 2 * buttonPad;
        g.buttons.push_back(Button{ImVec2(x - w, y), ImVec2(x, y + buttonH), it->action, *it->label, it->primary});
        x -= w + buttonGap;
    }
    std::reverse(g.buttons.begin(), g.buttons.end());
    y += buttonH;

    g.height = y + pad;
    return g;
}

// ── Drawing ────────────────────────────────────────────────────────────
void drawCaption()
{
    const KaiwaPalette &p = kaiwaTheme();
    ImFont *font = g_caption.font();
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const CaptionGeometry g = layoutCaption(font, g_view, size.x, g_dpi);

    draw->AddRectFilled(ImVec2(0, 0), size, colour(p.surface));
    draw->AddRect(ImVec2(0, 0), size, colour(p.accent), 0.0f, 0, (std::max)(1.0f, at(1, g_dpi)));

    draw->AddText(font, g.titleSize, g.title, colour(p.ink), g_view.title.c_str(), nullptr, g.titleWrap);
    draw->AddText(font, g.smallSize, g.position, colour(p.inkSoft), g_view.position.c_str());
    draw->AddText(font, g.bodySize, g.body, colour(p.ink), g_view.body.c_str(), nullptr, g.bodyWrap);

    bool overButton = false;
    const float rounding = at(4, g_dpi);
    for (const Button &b : g.buttons)
    {
        const bool hover = ImGui::IsMouseHoveringRect(b.min, b.max, false);
        overButton = overButton || hover;
        const ImVec4 &fill = b.primary ? (hover ? p.accentHover : p.accent) : (hover ? p.surfaceAlt : p.surface);
        draw->AddRectFilled(b.min, b.max, colour(fill), rounding);
        draw->AddRect(b.min, b.max, colour(b.primary ? p.accent : p.line), rounding, 0, (std::max)(1.0f, at(1, g_dpi)));
        const ImVec2 label = font->CalcTextSizeA(g.bodySize, FLT_MAX, 0.0f, b.label.c_str());
        draw->AddText(
            font, g.bodySize,
            ImVec2(std::floor((b.min.x + b.max.x - label.x) * 0.5f), std::floor((b.min.y + b.max.y - label.y) * 0.5f)),
            colour(b.primary ? p.accentInk : p.ink), b.label.c_str());
        if (hover && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            g_action.store(static_cast<int>(b.action));
        }
    }
    if (overButton)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
}

/// The dim: everything but the hole, in the dim's own pixels. Four bands
/// around the hole's rectangle, and its corners filled back in round.
void drawDim()
{
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    // Hard edges, as the GDI region had: anti-aliased bands would show a
    // faint seam where two of them meet.
    draw->Flags &= ~(ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AntiAliasedLines);
    const ImU32 black = ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, kDimAlpha));
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    if (!g_shownHole)
    {
        draw->AddRectFilled(ImVec2(0, 0), size, black);
        return;
    }
    const float l = static_cast<float>(g_shownHole->left - g_shownMonitor.left);
    const float t = static_cast<float>(g_shownHole->top - g_shownMonitor.top);
    const float r = static_cast<float>(g_shownHole->right - g_shownMonitor.left);
    const float b = static_cast<float>(g_shownHole->bottom - g_shownMonitor.top);
    draw->AddRectFilled(ImVec2(0, 0), ImVec2(size.x, t), black);
    draw->AddRectFilled(ImVec2(0, b), ImVec2(size.x, size.y), black);
    draw->AddRectFilled(ImVec2(0, t), ImVec2(l, b), black);
    draw->AddRectFilled(ImVec2(r, t), ImVec2(size.x, b), black);

    // Each corner: the square between the hole's corner and its arc, as a
    // fan from the corner - the region is star-shaped from there.
    const float radius = (std::min)({at(kHoleRadius, g_dpi), (r - l) * 0.5f, (b - t) * 0.5f});
    if (radius < 1.0f)
    {
        return;
    }
    struct Corner
    {
        ImVec2 corner;
        ImVec2 centre;
        float from;
    };
    constexpr float kPi = 3.14159265f;
    const Corner corners[] = {
        {ImVec2(l, t), ImVec2(l + radius, t + radius), kPi},
        {ImVec2(r, t), ImVec2(r - radius, t + radius), 1.5f * kPi},
        {ImVec2(r, b), ImVec2(r - radius, b - radius), 0.0f},
        {ImVec2(l, b), ImVec2(l + radius, b - radius), 0.5f * kPi},
    };
    constexpr int kSteps = 8;
    for (const Corner &c : corners)
    {
        for (int i = 0; i < kSteps; ++i)
        {
            const float a0 = c.from + 0.5f * kPi * static_cast<float>(i) / kSteps;
            const float a1 = c.from + 0.5f * kPi * static_cast<float>(i + 1) / kSteps;
            draw->AddTriangleFilled(
                c.corner, ImVec2(c.centre.x + radius * std::cos(a0), c.centre.y + radius * std::sin(a0)),
                ImVec2(c.centre.x + radius * std::cos(a1), c.centre.y + radius * std::sin(a1)), black);
        }
    }
}

/// Where the dim takes clicks: all of it but the hole's rectangle, in its
/// own pixels. The hole's rounded corners let clicks through too - a few
/// pixels, where GDI's region swallowed them.
std::vector<Kaiwa::Platform::Rect> dimRegion(const Tour::Rect &monitor, const std::optional<Tour::Rect> &hole)
{
    const int w = monitor.width();
    const int h = monitor.height();
    if (!hole || hole->empty())
    {
        return {{0, 0, w, h}};
    }
    const int l = hole->left - monitor.left;
    const int t = hole->top - monitor.top;
    const int r = hole->right - monitor.left;
    const int b = hole->bottom - monitor.top;
    return {{0, 0, w, t}, {0, b, w, h - b}, {0, t, l, b - t}, {r, t, w - r, b - t}};
}

bool sameText(const CaptionView &a, const CaptionView &b)
{
    return a.title == b.title && a.body == b.body && a.position == b.position && a.nextLabel == b.nextLabel &&
           a.skipLabel == b.skipLabel && a.leaveLabel == b.leaveLabel;
}

bool ensureWindows()
{
    const bool fresh = g_caption.window() == nullptr;
    if (!g_dim.create() || !g_caption.create())
    {
        LOG_INFO("Focus tour: could not create its windows\n");
        return false;
    }
    if (fresh)
    {
        // Worded in the learner's language from the start, as the GDI
        // caption was; refreshText() keeps it so.
        g_caption.setTitle(KaiwaUI::Text::tr("tour.window_title"));
    }
    return true;
}
} // namespace

Tour::Size measureCaption(const CaptionView &view, int width, unsigned monitorDpi)
{
    RECORD_CALL();
    if (!ensureWindows())
    {
        return Tour::Size{width, 0};
    }
    float height = 0.0f;
    g_caption.withContext(
        [&]
        {
            height = layoutCaption(g_caption.font(), view, static_cast<float>(width), monitorDpi == 0 ? 96 : monitorDpi)
                         .height;
        });
    return Tour::Size{width, static_cast<int>(std::ceil(height))};
}

void show(const Tour::Rect &monitor, const std::optional<Tour::Rect> &hole, const Tour::Rect &caption,
          const CaptionView &view, unsigned monitorDpi, bool dim)
{
    RECORD_CALL();
    if (!ensureWindows())
    {
        return;
    }
    const unsigned dpi = monitorDpi == 0 ? 96 : monitorDpi;
    const bool dpiChanged = dpi != g_dpi;
    if (!sameText(view, g_view))
    {
        g_view = view;
    }
    g_dpi = dpi;

    bool moved = false;
    if (dim)
    {
        if (!g_dimShown || !(monitor == g_shownMonitor) || hole != g_shownHole || dpiChanged)
        {
            g_dim.place(monitor.left, monitor.top, monitor.width(), monitor.height());
            g_dim.setInputRegion(dimRegion(monitor, hole));
            g_dim.show();
            g_shownMonitor = monitor;
            g_shownHole = hole;
            g_dimShown = true;
            g_dimDirty = true;
            moved = true;
        }
    }
    else if (g_dimShown)
    {
        g_dim.hide();
        g_dimShown = false;
    }

    if (moved || !(caption == g_shownCaption) || !g_captionShown)
    {
        g_caption.place(caption.left, caption.top, caption.width(), caption.height());
        g_caption.show();
        // After the dim, so the caption is above it.
        g_caption.raise();
        g_shownCaption = caption;
        g_captionShown = true;
    }
}

void frame()
{
    RECORD_CALL();
    g_dim.followPointer();
    if (g_dimShown && g_dimDirty)
    {
        g_dimDirty = false;
        g_dim.frame(drawDim, ImVec4(0, 0, 0, 0));
    }
    if (g_captionShown)
    {
        // Every frame: its buttons light under the pointer.
        g_caption.frame(drawCaption, kaiwaTheme().surface);
    }
}

void refreshText()
{
    RECORD_CALL();
    g_caption.setTitle(KaiwaUI::Text::tr("tour.window_title"));
}

void hide()
{
    RECORD_CALL();
    g_dim.hide();
    g_caption.hide();
    g_dimShown = false;
    g_captionShown = false;
    g_shownHole.reset();
    g_shownMonitor = {};
    g_shownCaption = {};
}

void raise()
{
    RECORD_CALL();
    if (g_dimShown)
    {
        g_dim.raise();
    }
    if (g_captionShown)
    {
        g_caption.raise();
    }
}

Action takeAction()
{
    return static_cast<Action>(g_action.exchange(static_cast<int>(Action::None)));
}

Snapshot snapshot()
{
    RECORD_CALL();
    Snapshot s;
    s.captionShown = g_captionShown && g_caption.visible();
    s.dimShown = g_dimShown && g_dim.visible();
    s.caption = g_shownCaption;
    s.dim = g_shownMonitor;
    s.hole = g_shownHole;
    s.tookFocus = (g_caption.window() != nullptr && Kaiwa::Platform::Overlay::isForeground(g_caption.window())) ||
                  (g_dim.window() != nullptr && Kaiwa::Platform::Overlay::isForeground(g_dim.window()));
    return s;
}

bool dimTakesClickAt(int x, int y)
{
    RECORD_CALL();
    if (!g_dimShown)
    {
        return false;
    }
    for (const Kaiwa::Platform::Rect &r : dimRegion(g_shownMonitor, g_shownHole))
    {
        const int lx = x - g_shownMonitor.left;
        const int ly = y - g_shownMonitor.top;
        if (lx >= r.x && ly >= r.y && lx < r.x + r.width && ly < r.y + r.height)
        {
            return true;
        }
    }
    return false;
}

void shutdown()
{
    RECORD_CALL();
    g_dim.destroy();
    g_caption.destroy();
    g_dimShown = false;
    g_captionShown = false;
}

} // namespace FocusLayer
