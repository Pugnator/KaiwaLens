/**
 * @file ocr_popups.cc
 * @brief The popups over a capture, as JText widgets (spec 025 T024).
 */

#include "ocr_popups.hpp"

#include "focus_tour.hpp"
#include "imgui_internal.h"
#include "jtext/jtext_widget.hpp"
#include "kaiwa_app.hpp"
#include "kaiwa_snippet.hpp"
#include "kaiwa_theme.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include "nihongo/grammar/stemmer_base.hpp"
#include "settings/manager.hpp"
#include "tour_anchors.hpp"

#include <algorithm>
#include <unordered_set>

namespace KaiwaUI::Popups
{
namespace
{

/// A popup with what the draw needs beside its model.
struct Popup
{
    Model model;
    std::vector<JText::Token> tokens;
    /// The layout, cached per ImGui context (the host's and the test host's
    /// fonts differ), since the font does not change under it.
    std::optional<JText::Layout> layout;
    ImGuiContext *layoutContext = nullptr;
    std::string lastHovered; ///< The hover debounce: the word last requested.
};

std::vector<Popup> g_popups;
bool g_headless = false;

// ── The pinned word ──────────────────────────────────────────────────
//
// A click (or Space) pins the card to its word: until the card closes,
// pointing at another word does not replace it. Reading a card and
// moving the mouse towards its buttons used to swap it for whatever word
// lay on the way. The pinned word is marked in the text it came from.
bool g_pinActive = false;
PopupInteraction::WordPosition g_pinned;
/// The word whose card is showing, however it was opened: where Space
/// steps on from.
PopupInteraction::WordPosition g_shown;

constexpr float kDefaultResultOpacity = 1.0f; ///< Only if the setting is missing; it ships as 0.7.
constexpr float kPad = 4.0f;                  ///< The box's padding, kBoxPad in the overlay.

float resultOpacity()
{
    // Key must match basic_settings.yml (ocr.overlay.*).
    return std::clamp(Settings::SettingsManager::get().getFloat("ocr.overlay.opacity_results", kDefaultResultOpacity),
                      0.2f, 1.0f);
}

void mark(const PopupInteraction::WordPosition &at, bool on)
{
    if (!at.valid() || at.popup >= static_cast<int>(g_popups.size()))
    {
        return;
    }
    auto &tokens = g_popups[static_cast<std::size_t>(at.popup)].tokens;
    if (at.token < static_cast<int>(tokens.size()))
    {
        tokens[static_cast<std::size_t>(at.token)].pinned = on;
    }
}

void pinWord(const PopupInteraction::WordPosition &at)
{
    RECORD_CALL();
    mark(g_pinned, false);
    g_pinned = at;
    g_shown = at;
    g_pinActive = true;
    mark(g_pinned, true);
    if (at.valid())
    {
        LOG_INFO("Popup: pin '{}'\n",
                 g_popups[static_cast<std::size_t>(at.popup)].model.words[static_cast<std::size_t>(at.token)].text);
    }
}

void unpinWord()
{
    RECORD_CALL();
    mark(g_pinned, false);
    g_pinned = {};
    g_pinActive = false;
}

/// Whether the card is pinned. A pin lasts as long as the card: once it
/// closes (Esc, or its own window), pointing at words opens cards again.
bool wordPinned()
{
    if (g_pinActive && kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Lookup)
    {
        unpinWord();
    }
    return g_pinActive;
}

/// Queue @p word for analysis and switch the UI to the word-info view.
/// addSnippet is a non-blocking enqueue, so this is safe from a draw. @p
/// context is the OCR line the word came from, recorded into the lookup
/// history (#368).
void requestWordInfo(const std::string &word, const std::string &context = {})
{
    if (word.empty() || !SnippetProcessor::get().addSnippet(word, context))
    {
        return; // nothing queued, so the card would show the last word
    }
    // Hover and click both arrive here, so this is the one place a real
    // look-up can be seen by the tour, whichever way it was made.
    FocusTour::note(Tour::Event::WordLookedUp);
    // Remember where to return on ESC: back to watching when the lookup was
    // opened from a watch-mode popup, otherwise to the static result view.
    const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    kaiwaLookupReturnMode.store(mode == KaiwaMode::Watch ? KaiwaMode::Watch : KaiwaMode::OCR_result,
                                std::memory_order_relaxed);
    kaiwaCurrentMode.store(KaiwaMode::Lookup, std::memory_order_relaxed);
}

/// Carry out whatever the policy decided. ScanFrom runs the deinflection
/// scan so verb chains resolve whole; everything else is looked up as-is.
bool execute(Popup &popup, const PopupInteraction::Decision &decision)
{
    RECORD_CALL();
    using PopupInteraction::Action;
    switch (decision.action)
    {
    case Action::LookupExact:
        popup.lastHovered = decision.identity;
        LOG_DEBUG("Popup lookup: {}\n", decision.payload);
        requestWordInfo(decision.payload, popup.model.text);
        return true;
    case Action::ScanFrom:
    {
        std::string resolved = Grammar::scanLookupPrefix(decision.payload);
        if (resolved.empty())
        {
            resolved = decision.fallback;
        }
        if (resolved.empty())
        {
            return false;
        }
        popup.lastHovered = decision.identity; // debounce on the word
        LOG_DEBUG("Popup scan lookup: {}\n", resolved);
        requestWordInfo(resolved, popup.model.text);
        return true;
    }
    case Action::ReturnToResults:
        SnippetProcessor::get().clearSnippet();
        kaiwaCurrentMode.store(kaiwaLookupReturnMode.load(std::memory_order_relaxed), std::memory_order_relaxed);
        return true;
    case Action::Dismiss:
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        return true;
    case Action::None:
    default:
        return false;
    }
}

std::vector<JText::Token> tokensOf(const Model &model)
{
    std::vector<JText::Token> tokens;
    tokens.reserve(model.words.size());
    int hue = 0;
    for (const auto &word : model.words)
    {
        JText::Token token;
        token.text = word.text;
        token.actionable = word.word;
        token.span = word.span;
        // Five hues cycled over the words that are words, so neighbours
        // differ - the palette role the card's examples use, measured on
        // the popup's ground like every other text role.
        token.role = word.word ? static_cast<JText::ColourRole>(static_cast<int>(JText::ColourRole::PopupWord0) +
                                                                (hue++ % KaiwaPalette::kExampleWords))
                               : JText::ColourRole::Ink;
        tokens.push_back(std::move(token));
    }
    return tokens;
}

/// Every popup as an ImGui window of the current context, at its box
/// relative to @p origin; the decisions acted on. Returns the hit
/// rectangles (screen pixels).
std::vector<PopupHost::Rect> drawAll(const ImVec2 &origin)
{
    RECORD_CALL();
    std::vector<PopupHost::Rect> hits;
    hits.reserve(g_popups.size());
    const KaiwaPalette &palette = kaiwaTheme();
    const float opacity = resultOpacity();
    const bool pinned = wordPinned();
    // A hover is the pointer arriving at a word, as WM_MOUSEMOVE was for the
    // RichEdit popups - not the pointer resting on one. Otherwise Escape
    // with the pointer on a word closes the card and the next frame opens
    // it again.
    const ImVec2 delta = ImGui::GetIO().MouseDelta;
    const bool moved = delta.x != 0.0f || delta.y != 0.0f; //-V550

    for (std::size_t p = 0; p < g_popups.size(); ++p)
    {
        Popup &popup = g_popups[p];
        const PopupHost::Rect &box = popup.model.box;
        const ImVec2 pos(static_cast<float>(box.left) - origin.x, static_cast<float>(box.top) - origin.y);
        const ImVec2 size(static_cast<float>(box.right - box.left), static_cast<float>(box.bottom - box.top));
        hits.push_back(box);

        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, palette.popupGround);
        ImGui::PushStyleColor(ImGuiCol_Border, palette.popupFrame);
        ImGui::PushStyleColor(ImGuiCol_Text, palette.popupInk);
        // The whole popup at the result opacity - ground, frame and words -
        // as the layered RichEdit windows were (LWA_ALPHA): every colour the
        // widget takes goes through GetColorU32, which applies it.
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kPad, kPad));
        const std::string name = "##popup" + std::to_string(p);
        JText::Interaction seen;
        bool background = false;
        if (ImGui::Begin(name.c_str(), nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoBringToFrontOnFocus))
        {
            if (g_headless)
            {
                // In the app the host is a topmost window over the card; in
                // the test host both are windows of one context, so the
                // popups are kept in front here instead.
                ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            }
            if (!popup.layout || popup.layoutContext != ImGui::GetCurrentContext())
            {
                JText::Request request;
                request.tokens = popup.tokens;
                request.direction = popup.model.vertical ? JText::Direction::Vertical : JText::Direction::Horizontal;
                // Fit the recognised box itself: the window is the box plus
                // its padding, so the drawing area is the box (R4).
                request.fit = {(std::max)(1.0f, size.x - 2.0f * kPad), (std::max)(1.0f, size.y - 2.0f * kPad)};
                request.lineGap = 0.0f;
                popup.layout = JText::layout(request, JText::measureWithCurrentFont());
                popup.layoutContext = ImGui::GetCurrentContext();
                LOG_INFO("Popup[{}]: {}, {} words, {:.0f} px, {:.0f}x{:.0f} at {},{}\n", p,
                         popup.model.vertical ? "vertical" : "horizontal", popup.tokens.size(), popup.layout->fontSize,
                         size.x, size.y, box.left, box.top);
            }
            const ImVec2 at(ImGui::GetWindowPos().x + kPad, ImGui::GetWindowPos().y + kPad);
            seen = JText::draw("w", *popup.layout, popup.tokens, at);
            // A click on the popup's own ground, outside every word: the
            // whole line, as clicking the RichEdit's border did.
            background = seen.clicked < 0 && ImGui::IsWindowHovered(ImGuiHoveredFlags_None) &&
                         ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        }
        ImGui::End();
        ImGui::PopStyleVar(4);
        ImGui::PopStyleColor(3);

        // What the pointer did, in the policy's terms.
        if (seen.clicked >= 0)
        {
            const auto decision = PopupInteraction::onClick(popup.model.words, seen.clicked, popup.model.spanSurfaces);
            if (execute(popup, decision))
            {
                pinWord({static_cast<int>(p), seen.clicked}); // the card stays on this word
            }
        }
        else if (background)
        {
            LOG_DEBUG("Clicked OCR popup: {}\n", popup.model.text);
            requestWordInfo(popup.model.text);
        }
        else if (seen.hovered >= 0 && !pinned && moved)
        {
            const auto decision =
                PopupInteraction::onHover(popup.model.words, seen.hovered, popup.model.spanSurfaces, popup.lastHovered);
            if (execute(popup, decision))
            {
                g_shown = {static_cast<int>(p), seen.hovered};
                LOG_INFO("Popup: hover '{}'\n", decision.identity); // quickstart item 3 counts these
            }
        }
    }
    return hits;
}

} // namespace

void setHeadless(bool headless)
{
    g_headless = headless;
}

void present(std::vector<Model> models)
{
    RECORD_CALL();
    clear();
    g_popups.reserve(models.size());
    PopupHost::Rect area;
    bool first = true;
    for (auto &model : models)
    {
        Popup popup;
        popup.tokens = tokensOf(model);
        popup.model = std::move(model);
        const PopupHost::Rect &box = popup.model.box;
        if (first)
        {
            area = box;
            first = false;
        }
        else
        {
            area.left = (std::min)(area.left, box.left);
            area.top = (std::min)(area.top, box.top);
            area.right = (std::max)(area.right, box.right);
            area.bottom = (std::max)(area.bottom, box.bottom);
        }
        g_popups.push_back(std::move(popup));
    }
    if (g_popups.empty())
    {
        return;
    }
    if (!g_headless)
    {
        // The host covers the popups and a little around them, no more:
        // where there is no popup the pointer falls through anyway, and a
        // smaller window is a smaller clear and swap every frame.
        area.left -= 2;
        area.top -= 2;
        area.right += 2;
        area.bottom += 2;
        if (!PopupHost::show(area))
        {
            LOG_ERROR("Popups: no host window; {} popup(s) not shown\n", g_popups.size());
            g_popups.clear();
        }
    }
}

void clear()
{
    RECORD_CALL();
    g_popups.clear();
    g_pinActive = false;
    g_pinned = {};
    g_shown = {};
    if (!g_headless)
    {
        PopupHost::hide();
    }
}

bool any()
{
    return !g_popups.empty();
}

void frame()
{
    if (g_popups.empty() || g_headless)
    {
        return;
    }
    std::vector<PopupHost::Rect> hits;
    PopupHost::frame([&] { hits = drawAll(PopupHost::origin()); });
    PopupHost::setHitRects(std::move(hits));
}

void drawInCurrentWindow()
{
    if (g_popups.empty())
    {
        return;
    }
    (void)drawAll(ImGui::GetMainViewport()->Pos);
}

bool step(int step)
{
    RECORD_CALL();
    std::vector<std::vector<bool>> words;
    words.reserve(g_popups.size());
    for (const Popup &popup : g_popups)
    {
        std::vector<bool> flags;
        flags.reserve(popup.model.words.size());
        for (const auto &word : popup.model.words)
        {
            flags.push_back(word.word);
        }
        words.push_back(std::move(flags));
    }
    const bool cardOpen = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup;
    const auto next = PopupInteraction::stepWord(words, cardOpen ? g_shown : PopupInteraction::WordPosition{}, step);
    if (!next.valid())
    {
        return false;
    }
    Popup &popup = g_popups[static_cast<std::size_t>(next.popup)];
    // Word by word: no construction spans, so each word gets its own card
    // rather than the pattern it belongs to.
    if (!execute(popup, PopupInteraction::onClick(popup.model.words, next.token, {})))
    {
        return false;
    }
    pinWord(next);
    LOG_INFO("Popup: step -> '{}' (popup {})\n", popup.model.words[static_cast<std::size_t>(next.token)].text,
             next.popup);
    return true;
}

std::optional<Tour::Rect> area()
{
    RECORD_CALL();
    Tour::Rect area;
    for (const Popup &popup : g_popups)
    {
        const auto &b = popup.model.box;
        area = Tour::unite(area, Tour::Rect{b.left, b.top, b.right, b.bottom});
    }
    return area.empty() ? std::nullopt : std::optional<Tour::Rect>(area);
}

std::vector<std::string> prefetchLookups()
{
    RECORD_CALL();
    // In reading order, deduplicated, and capped: a dense page has
    // thousands of words and the user will point at a handful, so the first
    // lines are the best guess and the rest is wasted work. [H] 160 - one
    // screenful of subtitles or a paragraph; not measured.
    constexpr std::size_t kMaxPrefetch = 160;
    std::vector<std::string> lookups;
    std::unordered_set<std::string> seen;
    const auto add = [&](const std::string &lookup)
    {
        if (!lookup.empty() && lookups.size() < kMaxPrefetch && seen.insert(lookup).second)
        {
            lookups.push_back(lookup);
        }
    };
    for (const Popup &popup : g_popups)
    {
        for (const auto &surface : popup.model.spanSurfaces)
        {
            add(surface);
        }
        for (const auto &word : popup.model.words)
        {
            if (word.word) // punctuation is never looked up
            {
                add(word.text);
            }
        }
    }
    return lookups;
}

std::optional<PopupInteraction::WordPosition> pinned()
{
    if (!g_pinActive)
    {
        return std::nullopt;
    }
    return g_pinned;
}

} // namespace KaiwaUI::Popups
