/**
 * @file ocr_popups.cc
 * @brief The popups over a capture, as JText widgets (spec 025 T024).
 */

#include "ocr_popups.hh"

#include "imgui_internal.h"
#include "jtext/jtext_widget.hh"
#include "kaiwa_app.hh"
#include "kaiwa_snippet.hh"
#include "kaiwa_theme.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "nihongo/grammar/stemmer_base.hh"
#include "settings/manager.hh"
#include "ui_tasks.hh"

#include <cstdint>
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
    LayoutCache layout;
    std::string lastHovered; ///< The hover debounce: the word last requested.
    /// What a click on each word looks up: the scan from it through the rest
    /// of the line (Grammar::scanLookupPrefix), so verb chains resolve whole.
    /// Made in the background once the popups are up; empty until then.
    std::vector<std::string> scanned;
};

std::vector<Popup> g_popups;
bool g_headless = false;
/// Which set of popups is up: an answer from the background for an earlier
/// set is dropped.
uint64_t g_generation = 0;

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

float resultOpacity()
{
    // Key must match settings.yml (ocr.overlay.*).
    return std::clamp(Settings::SettingsManager::get().getFloat("ocr.overlay.opacity_results", kDefaultResultOpacity),
                      0.2f, 1.0f);
}

void mark(const PopupInteraction::WordPosition &at, bool on)
{
    if (!at.valid() || at.popup >= static_cast<int32_t>(g_popups.size()))
    {
        return;
    }
    auto &tokens = g_popups[static_cast<std::size_t>(at.popup)].tokens;
    if (at.token < static_cast<int32_t>(tokens.size()))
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
    // Remember where to return on ESC: back to watching when the lookup was
    // opened from a watch-mode popup, otherwise to the static result view.
    const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    kaiwaLookupReturnMode.store(mode == KaiwaMode::Watch ? KaiwaMode::Watch : KaiwaMode::OCR_result,
                                std::memory_order_relaxed);
    kaiwaCurrentMode.store(KaiwaMode::Lookup, std::memory_order_relaxed);
}

/// The scan for each word of every popup, in the background (Lua: the
/// hover ran it inside a frame, against the prefetch's hold on the
/// interpreter). Once they are in, the prefetch is asked for the words a
/// hover will now send.
void scanInBackground()
{
    std::vector<std::vector<std::string>> payloads;
    payloads.reserve(g_popups.size());
    for (const Popup &popup : g_popups)
    {
        std::vector<std::string> lines;
        lines.reserve(popup.model.words.size());
        for (int32_t i = 0; i < static_cast<int32_t>(popup.model.words.size()); ++i)
        {
            const auto decision = PopupInteraction::onClick(popup.model.words, i, {});
            lines.push_back(decision.action == PopupInteraction::Action::ScanFrom ? decision.payload : std::string());
        }
        payloads.push_back(std::move(lines));
    }
    Tasks::run(
        [payloads = std::move(payloads), generation = g_generation]() mutable
        {
            for (auto &lines : payloads)
            {
                for (auto &payload : lines)
                {
                    payload = payload.empty() ? std::string() : Grammar::scanLookupPrefix(payload);
                }
            }
            Tasks::post(
                [scanned = std::move(payloads), generation]() mutable
                {
                    if (generation != g_generation || scanned.size() != g_popups.size())
                    {
                        return;
                    }
                    for (std::size_t p = 0; p < g_popups.size(); ++p)
                    {
                        g_popups[p].scanned = std::move(scanned[p]);
                    }
                    SnippetProcessor::get().prefetch(prefetchLookups());
                });
        });
}

/// Carry out whatever the policy decided. ScanFrom looks up the word's scan,
/// so verb chains resolve whole; everything else is looked up as-is. @p p
/// and @p token say which popup and word the decision is about.
bool execute(std::size_t p, int32_t token, const PopupInteraction::Decision &decision)
{
    Popup &popup = g_popups[p];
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
        popup.lastHovered = decision.identity; // debounce on the word
        const auto at = static_cast<std::size_t>(token);
        if (at < popup.scanned.size())
        {
            const std::string &resolved = popup.scanned[at].empty() ? decision.fallback : popup.scanned[at];
            if (resolved.empty())
            {
                return false;
            }
            LOG_DEBUG("Popup scan lookup: {}\n", resolved);
            requestWordInfo(resolved, popup.model.text);
            return true;
        }
        // Pointed at before the scans are in: this one is scanned on its
        // own, in the background, and looked up if the pointer is still on
        // it when the answer comes.
        Tasks::run(
            [payload = decision.payload, fallback = decision.fallback, identity = decision.identity,
             context = popup.model.text, p, generation = g_generation]
            {
                std::string resolved = Grammar::scanLookupPrefix(payload);
                Tasks::post(
                    [resolved = resolved.empty() ? fallback : std::move(resolved), identity, context, p, generation]
                    {
                        if (generation != g_generation || p >= g_popups.size() || g_popups[p].lastHovered != identity ||
                            resolved.empty())
                        {
                            return;
                        }
                        LOG_DEBUG("Popup scan lookup: {}\n", resolved);
                        requestWordInfo(resolved, context);
                    });
            });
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

/// Every popup as an ImGui window of the current context, at its box
/// relative to @p origin; the decisions acted on. Returns the hit
/// rectangles (screen pixels).
std::vector<PopupHost::Rect> drawAll(const ImVec2 &origin)
{
    RECORD_CALL();
    std::vector<PopupHost::Rect> hits;
    hits.reserve(g_popups.size());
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

        const Seen seen = drawOne("##popup" + std::to_string(p), static_cast<int32_t>(p), popup.model, popup.tokens,
                                  pos, size, opacity, Host::Window, /*front=*/g_headless, popup.layout);
        const bool background = seen.background;

        // What the pointer did, in the policy's terms.
        if (seen.clicked >= 0)
        {
            const auto decision = PopupInteraction::onClick(popup.model.words, seen.clicked, popup.model.spanSurfaces);
            if (execute(p, seen.clicked, decision))
            {
                pinWord({static_cast<int32_t>(p), seen.clicked}); // the card stays on this word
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
            if (execute(p, seen.hovered, decision))
            {
                g_shown = {static_cast<int32_t>(p), seen.hovered};
                LOG_INFO("Popup: hover '{}'\n", decision.identity); // quickstart item 3 counts these
            }
        }
    }
    return hits;
}

} // namespace

void lookupFromScreenText(std::string fromPoint, std::string context, bool withoutFocus)
{
    RECORD_CALL();
    if (fromPoint.empty())
    {
        return;
    }
    Tasks::run(
        [text = std::move(fromPoint), context = std::move(context), withoutFocus]
        {
            std::string resolved = Grammar::scanLookupPrefix(text);
            Tasks::post(
                [resolved = std::move(resolved), context, withoutFocus]
                {
                    if (resolved.empty())
                    {
                        return;
                    }
                    kaiwaCardWithoutFocus.store(withoutFocus, std::memory_order_relaxed);
                    requestWordInfo(resolved, context);
                    // Escape goes back to nothing: there is no capture result behind this card.
                    kaiwaLookupReturnMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
                });
        });
}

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
    scanInBackground();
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
    ++g_generation;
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

bool step(int32_t step)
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
    if (!execute(static_cast<std::size_t>(next.popup), next.token,
                 PopupInteraction::onClick(popup.model.words, next.token, {})))
    {
        return false;
    }
    pinWord(next);
    LOG_INFO("Popup: step -> '{}' (popup {})\n", popup.model.words[static_cast<std::size_t>(next.token)].text,
             next.popup);
    return true;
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
        for (std::size_t w = 0; w < popup.model.words.size(); ++w)
        {
            const auto &word = popup.model.words[w];
            if (word.word) // punctuation is never looked up
            {
                // What a hover sends: the word's scan once it is in.
                add(w < popup.scanned.size() && !popup.scanned[w].empty() ? popup.scanned[w] : word.text);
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
