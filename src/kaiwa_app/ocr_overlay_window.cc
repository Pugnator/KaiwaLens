#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <cstdint>
#include <GLFW/glfw3.h>
#include "kaiwa_app.hh"
#include "screen_text/session.hh"
#include "ocr/ocr_engine.hh"
#include "kaiwa_snippet.hh"
#include "ui_text.hh"
#include "nihongo/segmenter.hh"
#include "nihongo/grammar/constructions.hh"
#include "popup_text.hh"
#include "ocr_popups.hh"
#include "capture_toast.hh"
#include "logger/log.hpp"

#include <algorithm>
#include <mutex>
#include <thread>

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hh"
#endif

#include "settings/manager.hh"

#include "metrics/profiler.hh"
#include "window_show.hh"
#include "kaiwa/platform/platform.hh"

// ── UTF-8 helpers for vertical text ─────────────────────────────────
// Pure text geometry lives in popup_text.{hpp,cc} so it can be unit-tested
// without a window (tests/cpp/ui/tst_popup_text.cc); these thin aliases keep
// the call sites below unchanged.
static int32_t utf8CharCount(const char *s)
{
    return PopupText::utf8CharCount(s);
}

static constexpr float kDefaultSelectionOpacity = 0.3f;

static float getSelectionOpacity()
{
    // Key must match settings.yml (ocr.overlay.*) — the old flat keys
    // never existed there, so the shipped values were dead (#284).
    return Settings::SettingsManager::get().getFloat("ocr.overlay.opacity_selection", kDefaultSelectionOpacity);
}
std::string tokenizeForDisplay(const std::string &text)
{
    RECORD_CALL();
    // Locked before the object is touched: the previous order read
    // search->jmdict to decide readiness and only then took the lock (#328).
    auto search = SnippetProcessor::get().lockSearch();
    if (!search || !search->jmdict)
    {
        return text; // DictSearch not ready yet (before first snippet)
    }

    // The words are the scan's (Segmenter::words): the word a click at each
    // position looks up, so what is shown and what is looked up agree. Until
    // 2026-09-30 the overlay took the plain longest match and read
    // 3～4個食べたら as 個食 | べ | たら; until 2026-10-01 it read the scan
    // only on the render thread and fell back to a tokenizer of its own.
    std::string out;
    out.reserve(text.size() + text.size() / 2);
    for (const auto &word : Segmenter::words(text, *search))
    {
        if (!out.empty())
        {
            out += ' ';
        }
        out += word.text;
    }
    return out.empty() ? text : out;
}

void drawOCR_UI()
{
    RECORD_CALL();
    // Clean up any leftover OCR result popups from a previous capture
    destroyOcrPopups();

    // Always disable passthrough so mouse events reach the overlay,
    // regardless of whether the window was already visible.
    showSelectionWindow(overlayWindow);
    requestDismissHotkey(true);

    const OverlayBounds bounds = overlayBounds();

    glViewport(0, 0, bounds.width, bounds.height);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    glfwSetWindowPos(overlayWindow, bounds.x, bounds.y);
    glfwSetWindowSize(overlayWindow, bounds.width - 1, bounds.height - 1);
    // Choosing where Hear's subtitles go (spec 066): not an area to read, so no
    // OCR mask and no OCR wording; the sample line at the real size instead.
    const bool choosingHearArea = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::WatchSelect &&
                                  kaiwaHearSelecting.load(std::memory_order_relaxed);
    glfwSetWindowOpacity(overlayWindow, choosingHearArea ? 0.12f : getSelectionOpacity());

    if (selection_started)
    {
        if (choosingHearArea)
        {
            drawHearSelectionPreview(static_cast<float>(std::min(initial_x, current_x)),
                                     static_cast<float>(std::min(initial_y, current_y)),
                                     static_cast<float>(std::abs(current_x - initial_x)),
                                     static_cast<float>(std::abs(current_y - initial_y)));
        }
        auto *draw_list = ImGui::GetForegroundDrawList();
        draw_list->AddRect(ImVec2(static_cast<float>(initial_x), static_cast<float>(initial_y)),
                           ImVec2(static_cast<float>(current_x), static_cast<float>(current_y)),
                           IM_COL32(0, 255, 0, 255), 0.0f, 2.0f);
    }
    if (choosingHearArea)
    {
        ImGui::GetForegroundDrawList()->AddText(ImVec2(10.f, 10.f), IM_COL32(255, 255, 255, 230),
                                                KaiwaUI::Text::tr("hear.select.hint"));
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

#ifdef KAIWA_HAS_PADDLEOCR
    // Show OCR engine status indicator
    {
        auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
        const char *statusText = nullptr;
        ImU32 statusColor = IM_COL32(200, 200, 200, 180);

        if (ocrMgr.isProcessing())
        {
            statusText = KaiwaUI::Text::tr("capture.status.recognizing");
            statusColor = IM_COL32(255, 255, 100, 220);
        }
        else if (!ocrMgr.isReady())
        {
            statusText = KaiwaUI::Text::tr("capture.status.unavailable");
            statusColor = IM_COL32(255, 100, 100, 220);
        }

        if (statusText)
        {
            auto *draw_list = ImGui::GetForegroundDrawList();
            ImVec2 textPos(10.f, 10.f);
            draw_list->AddText(textPos, statusColor, statusText);
        }
    }
#endif

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
}

// Cached OCR result for persistent overlay rendering
#ifdef KAIWA_HAS_PADDLEOCR
static Kaiwa::OCR::OCREngineResult cachedOcrResult;
static Kaiwa::OCR::OCRManager::CaptureRegion cachedOcrRegion{};
static bool hasCachedOcrResult = false;
#endif

// Identical consecutive results must not rebuild the windows (no flicker).
static std::string g_lastResultSignature;

// ── Capture status toast (#278) ─────────────────────────────────────────
// A capture used to give no sign of life between mouse-up and popups, and
// failures (timeout, no text, engine down) were silent. The toast covers
// both. It is drawn with ImGui in a window of its own on every system
// (capture_toast.cc, spec 026 T081); this file decides what it says and
// for how long.
static std::string g_statusText;
static bool g_statusIsError = false;
static double g_statusHideAt = 0.0; // glfwGetTime deadline; 0 = sticky
static double g_statusStartedAt = 0.0;
static bool g_awaitingResult = false; // a capture is in flight
static int32_t g_statusX = 0;
static int32_t g_statusY = 0;

static void showStatus(const std::string &text, bool isError, double holdSeconds)
{
    RECORD_CALL();
    g_statusText = text;
    g_statusIsError = isError;
    g_statusHideAt = holdSeconds > 0.0 ? glfwGetTime() + holdSeconds : 0.0;
    LOG_INFO("Capture status{}: {}\n", isError ? " (error)" : "", text);
    CaptureToast::show(g_statusText, g_statusIsError, g_statusX, g_statusY);
}

void hideCaptureStatus()
{
    RECORD_CALL();
    g_awaitingResult = false;
    g_statusHideAt = 0.0;
    CaptureToast::hide();
}

void noteCaptureSubmitted(double x, double y, bool engineReady)
{
    RECORD_CALL();
    g_statusX = static_cast<int32_t>(x);
    g_statusY = static_cast<int32_t>(y) - 40; // just above the captured region
    if (g_statusY < 0)
    {
        g_statusY = static_cast<int32_t>(y) + 8;
    }

    if (!engineReady)
    {
        g_awaitingResult = false;
        // Missing files are the learner's to fix; say so, and how (a longer
        // time on screen: there is more to read).
        const bool missing = Kaiwa::OCR::OCRManager::get().modelsMissing();
        showStatus(KaiwaUI::Text::tr(missing ? "capture.status.models_missing" : "capture.status.models_failed"), true,
                   missing ? 8.0 : 4.0);
        return;
    }
    g_awaitingResult = true;
    g_statusStartedAt = glfwGetTime();
    showStatus(KaiwaUI::Text::tr("capture.status.recognizing"), false, 0.0);
}

void showCaptureFailed(double x, double y, bool refused, const std::string &reason)
{
    RECORD_CALL();
    g_statusX = static_cast<int32_t>(x);
    g_statusY = static_cast<int32_t>(y) - 40;
    if (g_statusY < 0)
    {
        g_statusY = static_cast<int32_t>(y) + 8;
    }
    g_awaitingResult = false;
    showStatus(refused ? KaiwaUI::Text::tr("capture.status.screen_refused")
                       : KaiwaUI::Text::fill("capture.status.screen_failed", {{"reason", reason}}),
               true, 5.0);
}

void updateCaptureStatus()
{
    RECORD_CALL();
    const double now = glfwGetTime();

    if (g_statusHideAt > 0.0 && now >= g_statusHideAt)
    {
        hideCaptureStatus();
        return;
    }

#ifdef KAIWA_HAS_PADDLEOCR
    // A capture that never produces popups (inference timeout / abandoned)
    // must not leave "Recognizing…" up forever.
    if (g_awaitingResult)
    {
        const double budget = static_cast<double>(Kaiwa::OCR::OCRManager::get().timeoutMs()) / 1000.0 + 1.0;
        if (now - g_statusStartedAt > budget)
        {
            g_awaitingResult = false;
            showStatus(KaiwaUI::Text::tr("capture.status.timed_out"), true, 3.0);
        }
    }
#endif
}

bool hasOcrPopups()
{
    return KaiwaUI::Popups::any();
}

bool stepOcrWord(int32_t step)
{
    return KaiwaUI::Popups::step(step);
}

void destroyOcrPopups()
{
    RECORD_CALL();
    const bool had = KaiwaUI::Popups::any();
    KaiwaUI::Popups::clear();
    g_lastResultSignature.clear();
    if (had)
    {
        requestDismissHotkey(false); // release the global ESC grab (#278)
    }
#ifdef KAIWA_HAS_PADDLEOCR
    hasCachedOcrResult = false;
#endif
}

std::vector<Kaiwa::OCR::OCRConstruction> constructionsForDisplay(const std::string &text)
{
    RECORD_CALL();
    // The OCR worker's own: nothing else calls this (Lua-locked, #329).
    static Grammar::ConstructionFinder constructionFinder;
    std::vector<Kaiwa::OCR::OCRConstruction> found;
    for (const auto &match : constructionFinder.find(text))
    {
        found.push_back({match.surface, match.name, match.from, match.to});
    }
    return found;
}

/// One popup's model (spec 025): the recognised box, which way it runs,
/// the raw line, and its words - tokenizeForDisplay's (認めました whole,
/// ならない as the lexicalised expression) - with the construction spans
/// the grammar finds in the line. Both were found by the OCR worker
/// (main.cc): this runs on the UI thread and only arranges them.
static KaiwaUI::Popups::Model buildPopupModel(const KaiwaUI::PopupHost::Rect &box, const std::string &text,
                                              const std::string &displayText,
                                              const std::vector<Kaiwa::OCR::OCRConstruction> &constructions,
                                              bool vertical)
{
    RECORD_CALL();
    KaiwaUI::Popups::Model model;
    model.box = box;
    model.vertical = vertical;
    model.text = text;

    // A line the worker did not split is one word: splitting it here would
    // be the scan, and the dictionary, inside a frame.
    const std::string display = !displayText.empty() ? displayText : text;
    std::string joined;
    std::vector<std::size_t> starts; // codepoint offset of each word in `joined`
    std::size_t cp = 0;
    for (std::size_t i = 0; i < display.size();)
    {
        const std::size_t space = display.find(' ', i);
        const std::string piece = display.substr(i, space == std::string::npos ? std::string::npos : space - i);
        if (!piece.empty())
        {
            model.words.push_back({piece, PopupText::hasJapanese(piece), -1});
            starts.push_back(cp);
            cp += static_cast<std::size_t>(utf8CharCount(piece.c_str()));
            joined += piece;
        }
        if (space == std::string::npos)
        {
            break;
        }
        i = space + 1;
    }

    // Constructions (#271): each span covers the words it overlaps. The
    // matches are codepoint ranges in the raw text, which the display
    // reproduces word by word; when it does not (a display from another
    // source), the surface is looked for in the joined words instead.
    const bool sameText = joined == text;
    for (const auto &match : constructions)
    {
        std::size_t from = match.from;
        std::size_t to = match.to;
        if (!sameText)
        {
            const std::size_t at = joined.find(match.surface);
            if (at == std::string::npos)
            {
                continue;
            }
            from = static_cast<std::size_t>(utf8CharCount(joined.substr(0, at).c_str()));
            to = from + static_cast<std::size_t>(utf8CharCount(match.surface.c_str()));
        }
        const int32_t span = static_cast<int32_t>(model.spanSurfaces.size());
        bool covered = false;
        for (std::size_t w = 0; w < model.words.size(); ++w)
        {
            const std::size_t begin = starts[w];
            const std::size_t end = w + 1 < starts.size() ? starts[w + 1] : cp;
            if (begin < to && end > from && model.words[w].span < 0)
            {
                model.words[w].span = span;
                model.words[w].overhangs = begin < from || end > to;
                covered = true;
            }
        }
        if (covered)
        {
            model.spanSurfaces.push_back(match.surface);
            LOG_DEBUG("Construction '{}' over words of popup\n", match.name);
        }
    }
    return model;
}

/// The models of the capture being presented, until present() takes them.
static std::vector<KaiwaUI::Popups::Model> g_pendingModels;

// One OCR item's box, padded, into a popup model.
static void createPopupFromBox(float originX, float originY, float p0x, float p0y, float p1x, float p1y, float p2x,
                               float p2y, float p3x, float p3y, const std::string &text, const std::string &displayText,
                               const std::vector<Kaiwa::OCR::OCRConstruction> &constructions, bool vertical)
{
    RECORD_CALL();
    float left = (std::min)({p0x, p1x, p2x, p3x}) + originX;
    float top = (std::min)({p0y, p1y, p2y, p3y}) + originY;
    float right = (std::max)({p0x, p1x, p2x, p3x}) + originX;
    float bottom = (std::max)({p0y, p1y, p2y, p3y}) + originY;

    constexpr float kBoxPad = 4.0f;
    left -= kBoxPad;
    top -= kBoxPad;
    right += kBoxPad;
    bottom += kBoxPad;
    if (right - left <= 0.0f || bottom - top <= 0.0f)
    {
        return;
    }

    // The engine says which way the text runs (spec 025 FR-013): it decided
    // that when it recognised the region.
    const int32_t numChars = utf8CharCount(text.c_str());
    const bool isVertical = vertical && (numChars >= 2);
    g_pendingModels.push_back(buildPopupModel({static_cast<int32_t>(left), static_cast<int32_t>(top),
                                               static_cast<int32_t>(right), static_cast<int32_t>(bottom)},
                                              text, displayText, constructions, isVertical));
}

#ifdef KAIWA_HAS_PADDLEOCR
namespace
{
/// A capture the screen text cache answered (spec 067): shown the next time
/// the results are presented, as a read capture's result is.
std::optional<std::pair<Kaiwa::OCR::OCREngineResult, Kaiwa::OCR::OCRManager::CaptureRegion>> g_cacheAnswer;

/// What the log says instead of a line of text the screen text cache read.
const std::string kNotLogged = "-";

/// The capture whose word boxes follow the screen while Auto Text Tracking
/// reads (FR-022): its area, until the learner dismisses it.
std::optional<Kaiwa::OCR::OCRManager::CaptureRegion> g_follow;
/// A rebuild from the cache is under way: it says nothing of its own (the
/// capture said it already), and is not a new capture to follow.
bool g_following = false;
} // namespace

void followScreenTextUnderCapture()
{
    RECORD_CALL();
    static uint64_t seen = 0;
    auto &session = Kaiwa::ScreenText::Session::get();
    const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    if (mode != KaiwaMode::OCR_result && mode != KaiwaMode::Lookup)
    {
        g_follow.reset(); // dismissed, or another mode took over
    }
    if (!session.on() || !g_follow)
    {
        seen = 0;
        return;
    }
    const uint64_t generation = session.generation();
    if (generation == seen)
    {
        return; // nothing read or changed since
    }
    seen = generation;
    const Kaiwa::ScreenText::Rect area{static_cast<int32_t>(g_follow->x), static_cast<int32_t>(g_follow->y),
                                       static_cast<int32_t>(g_follow->w), static_cast<int32_t>(g_follow->h)};
    auto now = session.followCapture(area);
    if (!now)
    {
        return;
    }
    if (now->items.empty())
    {
        // The screen holds none of it any more: no box shows text that is
        // gone. They come back if it is read there again.
        if (KaiwaUI::Popups::any())
        {
            LOG_INFO("[screen text] capture's word boxes taken down: the screen changed under them\n");
            destroyOcrPopups();
        }
        return;
    }
    // The same text keeps its boxes (presentOcrResult compares); changed
    // text is shown as it is now. The card, if one is open, is left alone.
    g_cacheAnswer.emplace(std::move(*now), *g_follow);
    g_following = true;
    presentOcrResult(false);
    g_following = false;
}

void submitCachedCapture(Kaiwa::OCR::OCREngineResult result, double x, double y, double w, double h)
{
    RECORD_CALL();
    g_cacheAnswer.emplace(std::move(result), Kaiwa::OCR::OCRManager::CaptureRegion{x, y, w, h});
    g_awaitingResult = true;
    g_statusStartedAt = glfwGetTime();
    kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
}
#endif

void presentOcrResult(bool takeFocus)
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
    Kaiwa::OCR::OCRManager::CaptureRegion region;
    Kaiwa::OCR::OCREngineResult result;
    // Text the screen text cache read stays out of the log (spec 067 FR-017):
    // a capture it answered, or a rebuild of the boxes it follows.
    const bool fromCache = g_cacheAnswer.has_value();
    if (g_cacheAnswer.has_value())
    {
        region = g_cacheAnswer->second;
        result = std::move(g_cacheAnswer->first);
        g_cacheAnswer.reset();
    }
    else
    {
        if (!ocrMgr.hasResult())
        {
            return;
        }
        auto capture = ocrMgr.popResult();
        region = capture.region;
        result = std::move(capture.result);
    }

    // Watch mode re-OCRs the same frame content whenever pixel noise trips the
    // change gate; identical text must not rebuild the windows (flicker).
    std::string signature;
    for (const auto &item : result.items)
    {
        signature += item.text;
        signature += '\x1f';
    }
    if (!takeFocus && signature == g_lastResultSignature && !signature.empty())
    {
        return;
    }

    // Destroy old popups before showing new results
    destroyOcrPopups();
    g_lastResultSignature = signature;

    cachedOcrRegion = region;
    cachedOcrResult = std::move(result);
    hasCachedOcrResult = true;
    // A capture shown while Auto Text Tracking reads: its boxes follow the
    // screen from now on (FR-022, followScreenTextUnderCapture). Not Watch's
    // results (takeFocus false), and not a rebuild of the one followed.
    if (takeFocus && !g_following)
    {
        if (Kaiwa::ScreenText::Session::get().on())
        {
            g_follow = region;
        }
        else
        {
            g_follow.reset();
        }
    }

    LOG_INFO("[OCR] Region origin: ({:.0f}, {:.0f})  size: {:.0f}x{:.0f}\n", cachedOcrRegion.x, cachedOcrRegion.y,
             cachedOcrRegion.w, cachedOcrRegion.h);

    // In reading order - rows top to bottom, or for vertical writing the
    // columns right to left - since the popups' creation order is the order
    // Space steps through them. The detector's own order is its contours'.
    std::vector<PopupText::TextBox> boxes;
    boxes.reserve(cachedOcrResult.items.size());
    for (const auto &item : cachedOcrResult.items)
    {
        std::vector<std::pair<float, float>> corners;
        for (const auto &p : item.polygon)
        {
            corners.emplace_back(p.x, p.y);
        }
        boxes.push_back(PopupText::boxAround(corners));
        boxes.back().vertical = item.vertical; // the engine's decision (R8)
    }
    g_pendingModels.clear();
    // Which lines are shown is the rule the screen text cache keeps too
    // (PopupText::judgeLines): confident, Japanese - a box of English UI
    // text, a score or noise is not shown (field report, 2026-09-24) - and
    // not the page's own furigana unless the learner asked for them
    // (Settings, Text recognition).
    std::vector<std::string> texts;
    std::vector<float> confidences;
    texts.reserve(cachedOcrResult.items.size());
    confidences.reserve(cachedOcrResult.items.size());
    for (const auto &item : cachedOcrResult.items)
    {
        texts.push_back(item.text);
        confidences.push_back(item.confidence);
    }
    const std::vector<PopupText::LineVerdict> verdicts = PopupText::judgeLines(
        boxes, texts, confidences, Settings::SettingsManager::get().getBool("ocr.hide_printed_furigana", true));
    for (const std::size_t i : PopupText::readingOrder(boxes))
    {
        const auto &item = cachedOcrResult.items[i];
        const std::string &said = fromCache ? kNotLogged : item.text;
        if (verdicts[i] == PopupText::LineVerdict::PrintedFurigana)
        {
            LOG_DEBUG("[OCR] Box[{}] skipped, printed furigana: {}\n", i, said);
        }
        else if (verdicts[i] == PopupText::LineVerdict::NoJapanese)
        {
            LOG_DEBUG("[OCR] Box[{}] skipped, no Japanese: {}\n", i, said);
        }
        if (verdicts[i] != PopupText::LineVerdict::Shown || item.polygon.size() < 4)
        {
            continue;
        }

        LOG_INFO("[OCR] Box[{}] text: {}{}\n", i, said,
                 fromCache ? " (Auto Text Tracking: its text is not logged)" : "");

        createPopupFromBox(static_cast<float>(cachedOcrRegion.x), static_cast<float>(cachedOcrRegion.y),
                           item.polygon[0].x, item.polygon[0].y, item.polygon[1].x, item.polygon[1].y,
                           item.polygon[2].x, item.polygon[2].y, item.polygon[3].x, item.polygon[3].y, item.text,
                           item.display_text, item.constructions, item.vertical);
    }
    // Popups exist → arm the global ESC dismiss hotkey (no focus is ever
    // taken); nothing recognized → say so instead of vanishing silently.
    const std::size_t popupCount = g_pendingModels.size();
    KaiwaUI::Popups::present(std::move(g_pendingModels));
    g_pendingModels.clear();
    if (KaiwaUI::Popups::any())
    {
        // The one number a learner feels on this path, from the moment the
        // capture was submitted (the selection drag before it is theirs).
        // Spec 025 SC-004 is judged on this line, before and after.
        LOG_INFO("Capture: {} popup(s) on screen {:.0f} ms after the capture was submitted\n", popupCount,
                 (glfwGetTime() - g_statusStartedAt) * 1000.0);
        // Over a corpus without its dictionaries the popups hold kanji one
        // by one with nothing behind them, which reads as broken tokenizing
        // (field report, 2026-09-28). Say why, and where the fix is.
        const DictionaryState dictionaries = dictionaryState();
        if (g_following)
        {
            // The capture said what it had to when it was shown.
        }
        else if (dictionaries == DictionaryState::Ready)
        {
            hideCaptureStatus();
        }
        else
        {
            g_awaitingResult = false;
            showStatus(KaiwaUI::Text::tr(dictionaries == DictionaryState::Missing
                                             ? "capture.status.no_dictionary"
                                             : "capture.status.dictionaries_incomplete"),
                       true, 6.0);
        }
        requestDismissHotkey(true);
        // A Wayland session has no global Escape to lend while the popups
        // are up: the shortcuts portal binds keys for good, and asks the
        // learner each time. So after a capture the invisible overlay takes
        // the keyboard instead - click-through, so the popups and whatever
        // is under them still get the pointer - and Escape reaches its key
        // callback (window.cc). A click elsewhere takes the focus back, as
        // anywhere (field report, GNOME 50, 2026-09-29).
        if (takeFocus && Kaiwa::Platform::session().session == Kaiwa::Platform::SessionType::Wayland)
        {
            glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
            glfwSetWindowOpacity(overlayWindow, 0.0f);
            restoreAndShow(overlayWindow);
            glfwFocusWindow(overlayWindow);
        }
        // The popups are up; the user is about to point at a word in one.
        // Start building those cards now, so the hover finds them ready.
        // The popups ask again once each word's scan is in (Popups::present).
        SnippetProcessor::get().prefetch(KaiwaUI::Popups::prefetchLookups());
    }
    else
    {
        if (g_following)
        {
            return; // nothing left to show; followScreenTextUnderCapture said so in the log
        }
        // Say which: nothing read at all, or only text that is not Japanese.
        const bool readSomething =
            std::any_of(cachedOcrResult.items.begin(), cachedOcrResult.items.end(),
                        [](const auto &item) { return item.confidence >= 0.3f && !item.text.empty(); });
        g_awaitingResult = false;
        showStatus(KaiwaUI::Text::tr(readSomething ? "capture.status.no_japanese" : "capture.status.no_text"), true,
                   2.5);
    }
    (void)takeFocus;
#else
    (void)takeFocus;
#endif
}

void drawOCR_Results()
{
    RECORD_CALL();
    // Hide the overlay - the popup host window handles the display
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
    {
        glfwSetWindowOpacity(overlayWindow, 0.0f);
    }

#ifdef KAIWA_HAS_PADDLEOCR
    presentOcrResult(/*takeFocus=*/true);
#endif
}
