/// @file lens.cc
/// @brief Spec 068: the lens driver and its host (research R1, R5, R7, R8).

#include "screen_text/lens.hh"

#include "capture_toast.hh"
#include "host_window.hh"
#include "kaiwa_app.hh"
#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/overlay.hh"
#include "kaiwa_theme.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "screen_text/annotator.hh"
#include "screen_text/session.hh"
#include "settings/manager.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"

#include <mutex>
#include <optional>

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Kaiwa::ScreenText::Lens
{

namespace
{
using Clock = std::chrono::steady_clock;

KaiwaUI::HostWindow g_host({"KaiwaLens Lens Mode", /*ordinary=*/false, /*clickThrough=*/true});

/// What the lens knows, on the main thread.
struct State
{
    uint64_t generation = UINT64_MAX; ///< the cache's, when lines were copied
    std::vector<CacheLine> lines;     ///< the current lines then
    std::unordered_map<uint64_t, AnnotatedLine> annotations;
    std::unordered_set<uint64_t> asked; ///< lines whose annotation is on its way
    uint32_t inflight = 0;              ///< annotation batches on the Local lane
    uint32_t epoch = 0;                 ///< bumped when the mode stops: late answers are dropped
    LayerChoice layers;
    KaiwaUI::FamiliarityRule rule;
    ReadingStyle style;
    Clock::time_point settingsAt{};
    Session::Hover hover;
    LensFrame frame;
    bool shown = false;
    bool dirty = false;      ///< lay the lens out again
    bool needsDraw = false;  ///< draw the laid-out frame
    Platform::Rect placedOn; ///< the monitor the host covers
    bool excluded = false;   ///< the stream leaves the host out by identity
    Clock::time_point shownAt{};
    bool loggedShow = false;
    // The card opened by hovering (US3 scenario 5).
    uint64_t hoverCardSeen = 0;       ///< the serial already followed
    bool hoverCardOpen = false;       ///< a card opened by hovering is up
    Platform::Rect hoverCardLine;     ///< the line it was opened on
    Clock::time_point outsideSince{}; ///< the pointer left the line and the card
    bool outside = false;
    Clock::time_point hoverCardAt{}; ///< when it was asked for
    bool hoverCardSeenUp = false;    ///< the card has been up since
    bool toldCannotDraw = false;     ///< FR-020 said for this press
};
State g;

constexpr auto kHoverCardLinger = std::chrono::milliseconds(300); ///< [H] research R4

/// The words of each described line, for lookups from the poll thread.
struct WordSpans
{
    std::string text;
    std::vector<std::pair<std::size_t, std::size_t>> words; ///< begin, end (code points)
};
std::mutex g_wordsMutex;
std::unordered_map<uint64_t, WordSpans> g_words;

void publishWords()
{
    std::unordered_map<uint64_t, WordSpans> words;
    for (const auto &[id, ann] : g.annotations)
    {
        WordSpans spans;
        spans.text = ann.text;
        for (const WordMark &w : ann.words)
        {
            spans.words.emplace_back(w.beginCp, w.endCp);
        }
        words.emplace(id, std::move(spans));
    }
    std::lock_guard<std::mutex> lock(g_wordsMutex);
    g_words = std::move(words);
}

bool inside(const Platform::Rect &r, int32_t x, int32_t y)
{
    return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}

/// A card opened by hovering closes when the pointer has left both its word's
/// line and the card for a moment, unless the learner clicked into it (the
/// card's window then has the keyboard). One opened another way is left alone.
void followHoverCard()
{
    const Session::HoverCard card = Session::get().lastHoverCard();
    const bool lookup = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup;
    if (card.serial != g.hoverCardSeen)
    {
        g.hoverCardSeen = card.serial;
        g.hoverCardOpen = true;
        g.hoverCardLine = card.line;
        g.outside = false;
        g.hoverCardAt = Clock::now();
        g.hoverCardSeenUp = false;
        return; // the card itself opens on a later frame
    }
    if (!g.hoverCardOpen)
    {
        return;
    }
    if (!lookup)
    {
        // Closed by the learner, or never opened (nothing was found): done.
        if (g.hoverCardSeenUp || Clock::now() - g.hoverCardAt > std::chrono::seconds(2))
        {
            g.hoverCardOpen = false;
        }
        return;
    }
    g.hoverCardSeenUp = true;
    // What the system says has the keyboard: GLFW's own attribute is the
    // thread's active window on Windows, which names a card shown without
    // activation too, so every card read as clicked into and none closed.
    if (overlayWindow != nullptr && Platform::Overlay::isForeground(overlayWindow))
    {
        g.hoverCardOpen = false; // clicked into: it stays until closed
        return;
    }
    const auto at = Platform::Display::pointer();
    if (!at)
    {
        return;
    }
    const bool overCard = overlayWindow != nullptr && Platform::Display::isVisible(overlayWindow) &&
                          inside(Platform::Display::windowRect(overlayWindow), at->first, at->second);
    if (overCard || inside(g.hoverCardLine, at->first, at->second))
    {
        g.outside = false;
        return;
    }
    if (!g.outside)
    {
        g.outside = true;
        g.outsideSince = Clock::now();
        return;
    }
    if (Clock::now() - g.outsideSince >= kHoverCardLinger)
    {
        LOG_INFO("[lens] the card opened by hovering closes: the pointer left it\n");
        g.hoverCardOpen = false;
        dismissWithEscape();
    }
}

constexpr std::size_t kBatch = 6; ///< lines per annotation task: a card asked meanwhile waits for one batch
constexpr auto kSettingsEvery = std::chrono::milliseconds(500);

void readSettings()
{
    auto &s = Settings::SettingsManager::get();
    LayerChoice l;
    l.furigana = s.getBool("ocr.screen_text.lens.furigana", true);
    l.boundaries = s.getBool("ocr.screen_text.lens.boundaries", true);
    l.familiarity = s.getBool("ocr.screen_text.lens.familiarity", true);
    l.grammar = s.getBool("ocr.screen_text.lens.grammar", false);
    l.hideKnownReadings = s.getBool("ocr.screen_text.lens.hide_known_readings", false);
    if (!(l == g.layers))
    {
        g.layers = l;
        g.dirty = true;
    }
    KaiwaUI::FamiliarityRule rule;
    rule.learningDays = s.getInt("strip.familiarity.learning_days", 2);
    rule.knownDays = s.getInt("strip.familiarity.known_days", 5);
    ReadingStyle style;
    style.mode = s.getString("strip.reading_mode", "kana");
    style.coverage = s.getString("strip.reading_coverage", "kanji");
    if (rule.learningDays != g.rule.learningDays || rule.knownDays != g.rule.knownDays || style.mode != g.style.mode ||
        style.coverage != g.style.coverage)
    {
        // Another rule or style: every line is described again.
        g.rule = rule;
        g.style = style;
        g.annotations.clear();
        g.asked.clear();
        g.dirty = true;
    }
    g.settingsAt = Clock::now();
}

void forgetEverything()
{
    {
        std::lock_guard<std::mutex> lock(g_wordsMutex);
        g_words.clear();
    }
    ++g.epoch;
    g.generation = UINT64_MAX;
    g.lines.clear();
    g.annotations.clear();
    g.asked.clear();
    g.inflight = 0;
    g.frame = {};
    g.hover = {};
}

/// Lines nearest the pointer first, so the lens fills in where the learner
/// is looking (data-model LensState::pending).
void askForAnnotations()
{
    if (g.inflight > 0)
    {
        return; // one batch at a time: the Local lane also builds the cards
    }
    std::vector<const CacheLine *> waiting;
    for (const CacheLine &line : g.lines)
    {
        if (g.annotations.count(line.id) == 0 && g.asked.count(line.id) == 0)
        {
            waiting.push_back(&line);
        }
    }
    if (waiting.empty())
    {
        return;
    }
    if (const auto at = Platform::Display::pointer())
    {
        const double px = at->first;
        const double py = at->second;
        std::sort(waiting.begin(), waiting.end(),
                  [&](const CacheLine *a, const CacheLine *b)
                  {
                      const auto d = [&](const CacheLine *l)
                      {
                          const double cx = l->bounds.x + l->bounds.width * 0.5;
                          const double cy = l->bounds.y + l->bounds.height * 0.5;
                          return (cx - px) * (cx - px) + (cy - py) * (cy - py);
                      };
                      return d(a) < d(b);
                  });
    }
    if (waiting.size() > kBatch)
    {
        waiting.resize(kBatch);
    }
    std::vector<std::pair<uint64_t, std::string>> batch;
    for (const CacheLine *line : waiting)
    {
        batch.emplace_back(line->id, line->text);
        g.asked.insert(line->id);
    }
    ++g.inflight;
    const uint32_t epoch = g.epoch;
    const KaiwaUI::FamiliarityRule rule = g.rule;
    const ReadingStyle style = g.style;
    KaiwaUI::Tasks::run(
        [batch, epoch, rule, style]
        {
            auto done = std::make_shared<std::vector<AnnotatedLine>>();
            for (const auto &[id, text] : batch)
            {
                done->push_back(annotate(id, text, rule, style));
            }
            KaiwaUI::Tasks::post(
                [done, epoch]
                {
                    if (epoch != g.epoch)
                    {
                        return; // the mode stopped meanwhile
                    }
                    g.inflight = g.inflight > 0 ? g.inflight - 1 : 0;
                    for (AnnotatedLine &a : *done)
                    {
                        g.asked.erase(a.lineId);
                        g.annotations[a.lineId] = std::move(a);
                    }
                    publishWords();
                    g.dirty = true;
                });
        });
}

/// The annotations of lines the cache no longer holds, or holds with another
/// text, are dropped (FR-004).
void prune()
{
    std::unordered_map<uint64_t, const CacheLine *> byId;
    for (const CacheLine &line : g.lines)
    {
        byId.emplace(line.id, &line);
    }
    for (auto it = g.annotations.begin(); it != g.annotations.end();)
    {
        const auto found = byId.find(it->first);
        if (found == byId.end() || found->second->text != it->second.text)
        {
            it = g.annotations.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

/// Screen pixels per desktop unit where the lens draws: 2 on a Retina Mac,
/// whose desktop is in points; 1 where the desktop is in pixels.
float pixelsPerUnit()
{
    GLFWwindow *w = g_host.window();
    if (w == nullptr)
    {
        return 1.0f;
    }
    int32_t fbW = 0;
    int32_t fbH = 0;
    int32_t winW = 0;
    int32_t winH = 0;
    glfwGetFramebufferSize(w, &fbW, &fbH);
    glfwGetWindowSize(w, &winW, &winH);
    return fbW > 0 && winW > 0 ? static_cast<float>(fbW) / static_cast<float>(winW) : 1.0f;
}

void place(const Platform::Rect &monitor)
{
    if (!g_host.create())
    {
        // FR-020: said once per press, with what still works; the log says why.
        if (!g.toldCannotDraw)
        {
            g.toldCannotDraw = true;
            const auto at = Platform::Display::pointer();
            CaptureToast::show(KaiwaUI::Text::tr("screen_text.lens.cannot_draw"), /*error=*/true,
                               at ? at->first : monitor.x + monitor.width / 2,
                               at ? at->second : monitor.y + monitor.height / 2);
        }
        return;
    }
    if (!(monitor == g.placedOn) || !g_host.visible())
    {
        g_host.place(monitor.x, monitor.y, monitor.width, monitor.height);
        g_host.setInputRegion({}); // every click reaches what is below (FR-003)
        if (g.placedOn.empty())
        {
            g.excluded = Platform::Overlay::excludeFromCapture(g_host.window(), true);
            LOG_INFO("[lens] host made; {}\n",
                     g.excluded ? "left out of the screen stream" : "in the screen stream: the cache must not read it");
        }
        g.placedOn = monitor;
    }
    if (!g_host.visible())
    {
        g_host.show();
    }
}

/// The desktop rectangles a frame paints, a little wider than its marks: a
/// text mark's pill may reach past its rectangle when the text is wide.
std::vector<Platform::Rect> paintedAreas(const LensFrame &frame)
{
    std::vector<Platform::Rect> out;
    out.reserve(frame.marks.size());
    for (const DrawnMark &m : frame.marks)
    {
        const bool text = m.kind == MarkKind::Reading || m.kind == MarkKind::Label;
        const float pad = text ? (m.x1 - m.x0) * 0.5f + m.size : 2.0f;
        const int32_t x0 = static_cast<int32_t>(std::floor(m.x0 - pad));
        const int32_t y0 = static_cast<int32_t>(std::floor(m.y0 - 2.0f));
        const int32_t x1 = static_cast<int32_t>(std::ceil(m.x1 + pad));
        const int32_t y1 = static_cast<int32_t>(std::ceil(m.y1 + 2.0f));
        out.push_back({x0, y0, x1 - x0, y1 - y0});
    }
    return out;
}

ImU32 colour(const ImVec4 &c, float alpha = 1.0f)
{
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

ImU32 toneColour(Tone tone)
{
    const KaiwaPalette &p = kaiwaTheme();
    switch (tone)
    {
    case Tone::Plain:
        return IM_COL32(240, 240, 240, 230);
    case Tone::Plain2:
        return IM_COL32(120, 190, 255, 230);
    case Tone::New:
        return colour(p.wordNew);
    case Tone::Learning:
        return colour(p.wordLearning);
    case Tone::Known:
        return colour(p.wordKnown);
    case Tone::Grammar:
        return IM_COL32(255, 170, 60, 235);
    }
    return IM_COL32(240, 240, 240, 230);
}

/// A text mark on a dark pill, legible over any page. A reading much wider
/// than its kanji shrinks, down to a readable floor.
void drawText(ImDrawList *draw, ImFont *font, const DrawnMark &m, float ox, float oy, ImU32 ink)
{
    float px = m.size;
    const float span = (m.vertical ? (m.y1 - m.y0) : (m.x1 - m.x0));
    if (m.vertical)
    {
        // Top to bottom beside the column, one character under another.
        std::vector<std::string> chars;
        for (std::size_t i = 0; i < m.text.size();)
        {
            std::size_t n = 1;
            const auto c = static_cast<unsigned char>(m.text[i]);
            n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            chars.push_back(m.text.substr(i, n));
            i += n;
        }
        if (chars.empty())
        {
            return;
        }
        const float need = px * static_cast<float>(chars.size());
        if (need > span * 1.6f)
        {
            px = std::max(9.0f, px * span * 1.6f / need);
        }
        const float total = px * static_cast<float>(chars.size());
        float y = (m.y0 + m.y1) * 0.5f - total * 0.5f - oy;
        const float x = m.x0 - ox;
        draw->AddRectFilled(ImVec2(x - 1, y - 1), ImVec2(x + px + 1, y + total + 1), IM_COL32(15, 15, 15, 170), 3.0f);
        for (const std::string &c : chars)
        {
            draw->AddText(font, px, ImVec2(x, y), ink, c.c_str());
            y += px;
        }
        return;
    }
    ImVec2 size = font->CalcTextSizeA(px, FLT_MAX, 0.0f, m.text.c_str());
    if (size.x > span * 1.6f && size.x > 0.0f)
    {
        px = std::max(9.0f, px * span * 1.6f / size.x);
        size = font->CalcTextSizeA(px, FLT_MAX, 0.0f, m.text.c_str());
    }
    const float x = (m.x0 + m.x1) * 0.5f - size.x * 0.5f - ox;
    const float y = m.y1 - size.y - oy;
    draw->AddRectFilled(ImVec2(x - 2, y), ImVec2(x + size.x + 2, y + size.y), IM_COL32(15, 15, 15, 170), 3.0f);
    draw->AddText(font, px, ImVec2(x, y), ink, m.text.c_str());
}

void drawFrame()
{
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    ImFont *font = g_host.font();
    const float ox = static_cast<float>(g.frame.monitor.x);
    const float oy = static_cast<float>(g.frame.monitor.y);
    for (const DrawnMark &m : g.frame.marks)
    {
        switch (m.kind)
        {
        case MarkKind::Reading:
            drawText(draw, font, m, ox, oy, IM_COL32(255, 245, 200, 255));
            break;
        case MarkKind::Label:
            drawText(draw, font, m, ox, oy, toneColour(m.tone));
            break;
        case MarkKind::Underline:
            draw->AddRectFilled(ImVec2(m.x0 - ox, m.y0 - oy), ImVec2(m.x1 - ox, m.y1 - oy), toneColour(m.tone));
            break;
        case MarkKind::Bracket:
        {
            const ImU32 c = toneColour(m.tone);
            draw->AddLine(ImVec2(m.x0 - ox, m.y1 - oy), ImVec2(m.x1 - ox, m.y1 - oy), c, 1.5f);
            draw->AddLine(ImVec2(m.x0 - ox, m.y0 - oy), ImVec2(m.x0 - ox, m.y1 - oy), c, 1.5f);
            draw->AddLine(ImVec2(m.x1 - ox, m.y0 - oy), ImVec2(m.x1 - ox, m.y1 - oy), c, 1.5f);
            break;
        }
        }
    }
}

} // namespace

GLFWwindow *window()
{
    return g_host.window();
}

LayerChoice layers()
{
    return g.layers;
}

void reloadSettings()
{
    readSettings();
}

std::optional<std::size_t> wordStart(uint64_t lineId, const std::string &text, std::size_t cp)
{
    std::lock_guard<std::mutex> lock(g_wordsMutex);
    const auto found = g_words.find(lineId);
    if (found == g_words.end() || found->second.text != text)
    {
        return std::nullopt;
    }
    for (const auto &[begin, end] : found->second.words)
    {
        if (cp >= begin && cp < end)
        {
            return begin;
        }
    }
    return std::nullopt;
}

void update()
{
    RECORD_CALL();
    auto &session = Session::get();
    followHoverCard();
    if (!session.on())
    {
        if (g.generation != UINT64_MAX || g_host.visible())
        {
            forgetEverything();
            if (g_host.visible())
            {
                g_host.hide();
            }
            g.shown = false;
        }
        return;
    }
    if (Clock::now() - g.settingsAt >= kSettingsEvery)
    {
        readSettings();
    }

    const uint64_t generation = session.generation();
    if (generation != g.generation)
    {
        g.lines = session.currentLines();
        g.generation = generation;
        prune();
        publishWords();
        g.dirty = true;
    }
    askForAnnotations();

    const bool shown = session.state() == SessionState::Reading && session.lensHeld();
    if (shown != g.shown)
    {
        g.shown = shown;
        g.dirty = true;
        if (shown)
        {
            g.shownAt = Clock::now();
            g.loggedShow = false;
            g.toldCannotDraw = false;
        }
        else if (g_host.visible())
        {
            g_host.hide(); // within one frame of the key's release (FR-001)
            if (!g.excluded)
            {
                session.setPainted({});
            }
        }
    }
    if (!g.shown)
    {
        return;
    }
    if (g.layers.grammar)
    {
        const Session::Hover hover = session.hovered();
        if (hover.lineId != g.hover.lineId || hover.cp != g.hover.cp)
        {
            g.hover = hover;
            g.dirty = true;
        }
    }
    if (!g.dirty)
    {
        return;
    }
    g.dirty = false;

    const Platform::Rect monitor = session.monitor();
    std::vector<const CacheLine *> lines;
    lines.reserve(g.lines.size());
    for (const CacheLine &line : g.lines)
    {
        lines.push_back(&line);
    }
    if (!monitor.empty())
    {
        place(monitor); // first: the layout's minimum sizes are in the host's pixels
    }
    LensMetrics metrics;
    metrics.pixelsPerUnit = pixelsPerUnit();
    g.frame = layoutLens(monitor, lines, g.annotations, g.layers, g.hover.lineId, g.hover.cp, metrics);
    if (monitor.empty())
    {
        return;
    }
    if (!g.excluded)
    {
        session.setPainted(paintedAreas(g.frame)); // X11, XWayland: its marks are not the page (R2)
    }
    g.needsDraw = true;
    if (!g.loggedShow)
    {
        // The inputs of a show (constitution II): no text of the screen.
        g.loggedShow = true;
        LOG_INFO("[lens] shown: {} line(s), {} annotated, {} waiting, {} mark(s); layers f{} b{} k{} g{}\n",
                 g.lines.size(), g.annotations.size(), g.lines.size() - std::min(g.lines.size(), g.annotations.size()),
                 g.frame.marks.size(), g.layers.furigana, g.layers.boundaries, g.layers.familiarity, g.layers.grammar);
    }
}

void frame()
{
    g_host.followPointer();
    if (!g.needsDraw || !g_host.visible())
    {
        return;
    }
    g.needsDraw = false;
    g_host.frame([] { drawFrame(); }, ImVec4(0, 0, 0, 0));
}

void shutdown()
{
    g_host.destroy();
}

} // namespace Kaiwa::ScreenText::Lens
