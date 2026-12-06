/**
 * @file watch_window.cc
 * @brief Watch zone (issue #273): continuously re-capture a selected screen
 *        region and re-OCR it when its content changes, then show the result
 *        as the reading strip (spec 022, US1).
 *
 * Flow: Ctrl+Alt+W → KaiwaMode::WatchSelect (rubber-band selection, same UI as
 * one-shot OCR) → mouse-up stores the region via setWatchRegion() and enters
 * KaiwaMode::Watch. drawKaiwa_watchWindow() then runs once per rendered frame:
 * on a throttled interval it has the region captured and compared against the
 * previous capture on the screen-reading thread (watch_window.hh), and submits
 * it to the OCR worker only when the pixels actually changed — an unchanged
 * subtitle costs one small BitBlt and one absdiff, no inference, and neither
 * on the UI thread. Results are presented without taking focus so the video
 * keeps playing undisturbed. Ctrl+Alt+W again exits.
 *
 * ── Two presentations, and why both are still here ──────────────────────
 *
 * `strip.enabled` chooses between them, and BOTH are built:
 *
 *   true  the reading strip — one line beneath the region, each word with
 *         its reading above it and coloured by how well it is known.
 *   false the Win32 popups Watch used before the strip existed, drawn over
 *         the source text exactly as they always were.
 *
 * The spec's plan was for the strip to replace the popups outright. It is a
 * setting instead because the owner playtested the popup presentation on
 * 2026-09-05 and endorsed its shape, and a feature that removes something
 * somebody likes should at least leave the door open. The one-shot capture
 * path is untouched either way: it never used this file.
 */

#include "kaiwa_app.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "settings/manager.hh"
#include "flashcard_save.hh"
#include "translation_worker.hh"
#include "ui_tasks.hh"
#include "watch_window.hh"
#include "watch_band.hh"
#include "watch_screenshot.hh"
#include "watch_cadence.hh"
#include "watch_stability.hh"
#include "watch_words.hh"
#include "watch_frames.hh"
#include "watch_hearing.hh"
#include "watch_tuning.hh"
#include "capture_toast.hh"
#include "ui_text.hh"
#include "kaiwa/platform/locations.hh"
#include <chrono>
// LOG_WARN/LOG_ERROR are defined here, not by the project logger. This must be
// unconditional: the no-PaddleOCR branch below logs a warning, and pulling the
// macro in only under KAIWA_HAS_PADDLEOCR meant that branch never compiled.
#include "ocr/ocr_log.hh"

#define GLFW_INCLUDE_NONE
#include <cstdint>
#include <GLFW/glfw3.h>
#include "kaiwa/platform/overlay.hh"
#include "kaiwa/platform/display.hh"
#include "imgui.h"
#include "hear_layout.hh"

#ifdef KAIWA_HAS_PADDLEOCR
#include "kaiwa_snippet.hh"
#include "kaiwa_theme.hh"
#include "reading_strip.hh"
#include "reading_strip_window.hh"
#include "host_window.hh"
#include "familiarity.hh"

#include "imgui.h"
#include "lookup_log.hh"
#include "nihongo/segmenter.hh"

#include "ocr/image_utils.hh"
#include "ocr/ocr_manager.hh"
#include "ocr/raster.hh"

#include "popup_text.hh"
#include "popup_interaction.hh"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>
#endif

#include <condition_variable>
#include <deque>
#include <unordered_map>
#include <exception>
#include <mutex>
#include <thread>

/* ── The screen-reading thread ─────────────────────────────────────────── */

namespace KaiwaUI::ScreenReads
{
namespace
{
struct Reader
{
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> reads;
    bool stopping = false;
    std::thread thread;
};

// Never destroyed, as ui_tasks.cc's state: if the exit never reaches
// shutdown(), the thread ends with the process instead of a joinable
// std::thread's destructor ending the process with std::terminate.
Reader &reader()
{
    static Reader *r = new Reader;
    return *r;
}

void loop(Reader &r)
{
    for (;;)
    {
        std::function<void()> next;
        {
            std::unique_lock lock(r.mutex);
            r.wake.wait(lock, [&r] { return r.stopping || !r.reads.empty(); });
            if (r.stopping)
            {
                return;
            }
            next = std::move(r.reads.front());
            r.reads.pop_front();
        }
        // A read that throws is one tick without a picture, not the end of
        // the thread every later tick needs.
        try
        {
            next();
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("Screen read failed: {}\n", e.what());
        }
    }
}
} // namespace

void run(std::function<void()> read)
{
    Reader &r = reader();
    {
        std::lock_guard lock(r.mutex);
        if (r.stopping)
        {
            return;
        }
        if (!r.thread.joinable())
        {
            r.thread = std::thread(loop, std::ref(r));
        }
        r.reads.push_back(std::move(read));
    }
    r.wake.notify_one();
}

void shutdown()
{
    Reader &r = reader();
    {
        std::lock_guard lock(r.mutex);
        r.stopping = true;
        // Nobody is left to see what a waiting read would find.
        r.reads.clear();
    }
    r.wake.notify_one();
    if (r.thread.joinable())
    {
        r.thread.join();
    }
}
} // namespace KaiwaUI::ScreenReads

namespace
{
struct WatchState
{
    double x = 0, y = 0, w = 0, h = 0;
    double intervalSec = 0.4;
    double diffThreshold = 2.0;
    double lastCaptureTime = 0.0;
    /// Which watch this is: moved on whenever a region is armed, so a read
    /// that answers an earlier one is dropped when it lands.
    uint32_t session = 0;
    /// A read is out on the screen-reading thread. A tick that comes due
    /// meanwhile is skipped, not queued behind it: a slow grab must not
    /// turn into a backlog of stale pictures.
    bool reading = false;
    /// A refused share has been said, once (spec 032 T021).
    bool toldRefused = false;
    /// A cropped retry returned no trusted text; probe the complete region
    /// once before trusting the remembered subtitle position again.
    std::atomic<bool> forceFullCapture{false};
    std::atomic<uint64_t> captureCount{0};
    std::atomic<uint64_t> adaptiveCropCount{0};
    std::atomic<uint64_t> fullRetryCount{0};
    std::atomic<uint64_t> blankResultCount{0};
    std::atomic<uint64_t> captureMicros{0};
    double metricsAt = 0.0;
    /// The hearing status already said on screen, so each change is said once.
    std::string toldHearing;
    /// The problem that status put in the capture toast, while it may still
    /// be there: taken down when hearing recovers or the area changes.
    std::string hearingToast;
};

/// Hear (spec 066) has its own area and transcript. It shares the frame and
/// strip renderer with Watch, but its session flag and audio rectangle remain
/// independent so both modes can run together.
struct Spoken
{
    std::string text;
    std::vector<KaiwaUI::Strip::Token> tokens;
};

struct HearState
{
    double x = 0.0, y = 0.0, w = 0.0, h = 0.0; ///< Hear's independent subtitle area
    float fontPx = 32.0f;                      ///< hear.font_px
    std::string lastPartial;                   ///< the previous unfinished text of this sentence, for what is stable
    std::string shownPartial;                  ///< the unfinished text last put up for this sentence
    uint32_t textRgb = 0xffffff;               ///< hear.text_color: the colour of all the text, 0xRRGGBB
    double lineSeconds = 12.0; ///< hear.line_seconds: the text goes this long after the last words heard
    double lastLineAt = 0.0;   ///< glfwGetTime() of the last words heard
    bool pinned = false;       ///< a key or a click came since: the text stays until the next words
    /// The transcript the area shows (spec 066): the sentences heard since the
    /// area was last cleared, the newest at the end, and the sentence still
    /// being said, fainter. When the next one does not fit, the area is cleared
    /// and the page starts again with it (owner, 2026-10-15).
    std::deque<Spoken> history;
    Spoken current;
    bool hasCurrent = false;
    std::atomic<uint32_t> asked{0}; ///< word lookups asked for (the lookup thread reads it, to skip a stale one)
    uint32_t applied = 0;           ///< the newest answer shown: an older one that arrives late is dropped
    bool dirty = false;             ///< the transcript changed: compose the strip's line again
    int32_t hoverToken = -1;        ///< the word the pointer rests on, for the card
    double hoverSince = 0.0;
    bool cardOpened = false;
    double settingsAt = 0.0; ///< glfwGetTime() of the last read of the settings
    bool placed = false;     ///< the host has been put on the area
    /// The host is drawn when something changed, the pointer is over it (a
    /// word is pointed at), or now and then; not on every frame of the
    /// application, which was a full render and swap of a window that has not
    /// changed. What was drawn last stays on screen.
    bool rendered = false; ///< the host holds a frame of the current content
    double drawnAt = 0.0;  ///< glfwGetTime() of the last frame drawn
    double raisedAt = 0.0; ///< glfwGetTime() of the last time the text was put back on top
};

HearState g_hear;
std::atomic<bool> g_hearEscape{false};  ///< Escape was pressed: clear the subtitles
std::atomic<bool> g_watchEscape{false}; ///< Escape was pressed: hide Watch's readings
std::atomic<bool> g_hearInput{false};   ///< another key, or a click: keep them

WatchState g_watch;
KaiwaUI::Watch::Stability g_stability;

/// Takes down the hearing problem Watch put in the toast, unless the toast
/// has since been given something else to say. The toast has no timeout, so
/// a problem from a wrong area stayed up over the right one.
void withdrawHearingToast()
{
    if (!g_watch.hearingToast.empty())
    {
        CaptureToast::hideIf(g_watch.hearingToast);
        g_watch.hearingToast.clear();
    }
}
struct ScreenshotState
{
    bool requested = false;
    bool busy = false;
    Kaiwa::Platform::Image overlay;
};
ScreenshotState g_screenshot;

#ifdef KAIWA_HAS_PADDLEOCR
/// The screen-reading thread's own memory: the frame the last change was
/// measured against, and the watch it belongs to. No other thread touches
/// it, so it needs no lock; a re-armed region is noticed by its session.
KaiwaUI::Watch::FrameMemory g_readMemory;

/* ── The strip ──────────────────────────────────────────────────────── */

/// The overlay's own size floor, from captureOverlayInit (NC-2).
constexpr int32_t kOverlayMinW = 640;
constexpr int32_t kOverlayMinH = 480;

struct StripState
{
    bool enabled = true;
    KaiwaUI::FamiliarityRule rule;
    /// True while the strip owns the overlay's geometry, so the restore on
    /// the way out happens exactly once and only if it is owed.
    bool ownsHost = false;
    double raisedAt = 0.0; ///< glfwGetTime() of the last time the strip was put back on top
    /// The overlay's size floor, saved before the strip lowers it. The
    /// overlay is normally a monitor-sized surface with a 640x480 minimum
    /// (NC-2); a subtitle strip is a fraction of that in both directions,
    /// and without this the window simply refuses to be the size the
    /// placement asked for.
    int32_t savedMinW = 640;
    int32_t savedMinH = 480;
    /// The text last turned into a line. Watch re-OCRs whenever pixel noise
    /// trips the change gate, and rebuilding an identical line would throw
    /// away the measurement and flicker for nothing.
    std::string lastText;
    std::string readingMode = "kana";
    std::string readingCoverage = "kanji";
    bool onSubtitles = false;
    /// Escape hid the readings: they stay hidden until the subtitle is another one.
    bool dismissed = false;
    std::string dismissedText;
    std::vector<KaiwaUI::Strip::SourceLine> sourceLines;
    /// How big the last measured lines' glyphs were (spec 036): kept across
    /// an unchanged line, so the strip does not change size with pixel noise.
    float glyphSize = 0.0f;
    /// A line was built and has not been logged yet. The log wants the
    /// placement too, and the placement is only known once the strip has
    /// been measured - which happens a few statements later, in the draw.
    bool pendingLog = false;
    /// The word under the pointer, since when, and whether its card was
    /// opened: a card opens after a short rest on a word, not as the
    /// pointer crosses the strip on its way somewhere else.
    int32_t hoverToken = -1;
    double hoverSince = 0.0;
    bool cardOpened = false;
    int32_t cardToken = -1;
    std::string cardLineText;
    /// A card was opened from the strip: on the way back, the line is
    /// coloured again, since the card was a lookup and may have saved
    /// the word.
    bool recolour = false;
    /// Which request for the line's words is the latest. The words come
    /// back from the Local lane; an answer to an older request - a line
    /// since replaced, a colouring since asked again - is dropped.
    std::atomic<uint32_t> wordsAsked{0};
};

/// How long the pointer rests on a word before its card opens. [H]
constexpr double kCardDwellSec = 0.35;

StripState g_strip;

/// Distinct days this word was looked up (watch_words.cc: shared with Lens
/// Mode, asked on the Local lane only).
using KaiwaUI::Watch::distinctDaysOf;

/// The OCR result's items as one line, in the order the engine returned
/// them, low-confidence boxes and boxes without Japanese dropped exactly
/// as the popup path drops them.
/// What the strip reads from one OCR result: the line's text, and how big
/// its glyphs are (spec 036).
using Recognised = KaiwaUI::Watch::Observation;

struct WatchCapture
{
    Kaiwa::OCR::Raster::Image image;
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
};

/// OCR detectors occasionally return the same subtitle twice: one contour for
/// the glyph fill and another for its outline/shadow.  Letting both through
/// makes the strip repeat a word and also sends duplicate work to the
/// tokenizer.  Only collapse boxes that substantially cover one another and
/// whose text is equal (or one is a truncated copy of the other); neighbouring
/// words remain independent.
bool duplicateRecognition(const PopupText::TextBox &left, const std::string &leftText, const PopupText::TextBox &right,
                          const std::string &rightText)
{
    if (leftText.empty() || rightText.empty())
    {
        return false;
    }
    const bool sameText = leftText == rightText || leftText.find(rightText) != std::string::npos ||
                          rightText.find(leftText) != std::string::npos;
    if (!sameText)
    {
        return false;
    }
    const float leftArea = left.w * left.h;
    const float rightArea = right.w * right.h;
    if (leftArea <= 0.0f || rightArea <= 0.0f)
    {
        return false;
    }
    const float overlapWidth = std::max(0.0f, std::min(left.x + left.w, right.x + right.w) - std::max(left.x, right.x));
    const float overlapHeight =
        std::max(0.0f, std::min(left.y + left.h, right.y + right.h) - std::max(left.y, right.y));
    const float overlap = overlapWidth * overlapHeight;
    return overlap / std::min(leftArea, rightArea) >= 0.65f;
}

Recognised joinRecognised(const Kaiwa::OCR::OCREngineResult &result, double regionX, double regionY)
{
    // In reading order: a two-column vertical subtitle is one line read
    // right column first, whatever order the detector found the boxes in.
    std::vector<PopupText::TextBox> boxes;
    boxes.reserve(result.items.size());
    for (const auto &item : result.items)
    {
        std::vector<std::pair<float, float>> corners;
        for (const auto &p : item.polygon)
        {
            corners.emplace_back(p.x, p.y);
        }
        boxes.push_back(PopupText::boxAround(corners));
        boxes.back().vertical = item.vertical; // the engine's decision (spec 025 R8)
    }
    // The page's own furigana, as in the popups: not part of the line.
    std::vector<bool> furigana(boxes.size(), false);
    if (Settings::SettingsManager::get().getBool("ocr.hide_printed_furigana", true))
    {
        std::vector<std::string> texts;
        texts.reserve(result.items.size());
        for (const auto &item : result.items)
        {
            texts.push_back(item.text);
        }
        furigana = PopupText::printedFurigana(boxes, texts);
    }
    // Pick one representative for an overlapping duplicate before joining.
    // Keep the detector's reading order; replacing a weaker box in place
    // preserves the position of the subtitle line.
    std::vector<std::size_t> selected;
    selected.reserve(boxes.size());
    for (const std::size_t index : PopupText::readingOrder(boxes))
    {
        const auto &item = result.items[index];
        if (item.confidence < 0.3f || !PopupText::hasJapanese(item.text) || furigana[index])
        {
            continue;
        }
        bool merged = false;
        for (std::size_t &kept : selected)
        {
            if (!duplicateRecognition(boxes[kept], result.items[kept].text, boxes[index], item.text))
            {
                continue;
            }
            if (item.confidence > result.items[kept].confidence)
            {
                kept = index;
            }
            merged = true;
            break;
        }
        if (!merged)
        {
            selected.push_back(index);
        }
    }

    Recognised out;
    std::vector<float> sizes;
    for (const std::size_t index : selected)
    {
        const auto &item = result.items[index];
        if (item.confidence < 0.3f || !PopupText::hasJapanese(item.text) || furigana[index])
        {
            continue;
        }
        if (!out.text.empty())
        {
            out.text += ' ';
        }
        const auto begin = static_cast<std::size_t>(PopupText::utf8CharCount(out.text.c_str()));
        out.text += item.text;
        const auto end = static_cast<std::size_t>(PopupText::utf8CharCount(out.text.c_str()));
        const auto &box = boxes[index];
        out.sourceLines.push_back(
            {{box.x + static_cast<float>(regionX), box.y + static_cast<float>(regionY), box.w, box.h},
             begin,
             end,
             box.vertical});
        if (item.glyph_size > 0.0f)
        {
            sizes.push_back(item.glyph_size);
        }
    }
    // The typical size, not the largest: a title above a subtitle does not
    // make the strip a title.
    if (!sizes.empty())
    {
        std::nth_element(sizes.begin(), sizes.begin() + static_cast<std::ptrdiff_t>(sizes.size() / 2), sizes.end());
        out.glyphSize = sizes[sizes.size() / 2];
    }
    return out;
}

/// Tokenize the line and give each word what the strip needs to draw it.
///
/// The dictionary work is per OCR result, not per frame (research R7), and
/// under `lockSearch()` because DictSearch is not internally synchronized
/// (#328). Held across the tokenize and the per-token queries. On the Local
/// lane (requestWords): the lock can wait out a whole card being built.
/// The words of @p text - their readings, and how well each is known - made
/// on the Local lane and put on the strip when they come back, if the strip
/// still shows @p text. The tokenizer (Lua, under lockSearch), the lookup
/// counts and the flashcard check are all queries, and until 2026-10-06 they
/// ran in the frame that found the line: the UI thread waits for none of
/// them (owner, 2026-10-06). Until the answer, the strip shows what it had:
/// the line plain, or its earlier colours.
void requestWords(const std::string &text)
{
    const uint32_t asked = ++g_strip.wordsAsked;
    const KaiwaUI::FamiliarityRule rule = g_strip.rule;
    const std::string readingMode = g_strip.readingMode;
    const std::string readingCoverage = g_strip.readingCoverage;
    KaiwaUI::Tasks::run(
        [text, rule, asked, readingMode, readingCoverage]
        {
            if (asked != g_strip.wordsAsked.load())
            {
                return; // superseded while waiting on the Local lane
            }
            // Saved to the flashcards: Anki has it, by the local record -
            // never a request to Anki per line.
            KaiwaUI::Strip::Line words = KaiwaUI::Strip::buildLine(text, KaiwaUI::Watch::tokenize(text), rule,
                                                                   distinctDaysOf, KaiwaUI::Flashcards::isSaved, {});
            for (auto &token : words.tokens)
            {
                token.annotations = Nihongo::readingAnnotations(token.surface, token.dictionaryForm, token.reading,
                                                                readingMode, readingCoverage);
            }
            KaiwaUI::Tasks::post(
                [words, asked]
                {
                    if (asked != g_strip.wordsAsked || !KaiwaUI::Strip::hasLine() ||
                        KaiwaUI::Strip::currentLine().text != words.text)
                    {
                        return; // another line, or a later colouring of this one
                    }
                    // The line as it is now: its translation may have come
                    // back while the words were being looked up.
                    KaiwaUI::Strip::Line line = KaiwaUI::Strip::currentLine();
                    line.tokens = words.tokens;
                    line.noWordsRecognised = words.noWordsRecognised;
                    line.wordsPending = false;
                    KaiwaUI::Strip::setLine(std::move(line));
                    g_strip.pendingLog = true;
                });
        });
}

/// What a read of the watched region found, on the UI thread: the toast a
/// refused share earns, and a changed frame for the OCR worker.
void onWatchRead(uint32_t session, bool got, bool refused, const std::string &why, WatchCapture changed)
{
    g_watch.reading = false;
    KaiwaUI::WatchTuning::suspendCapture(g_screenshot.busy);
    // A read for a region since re-armed, or one that lands after Watch was
    // left - a card opened from the strip, Escape: its frame belongs to
    // nobody, and submitted now it would come back as a result in whatever
    // mode came next.
    if (session != g_watch.session || kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Watch)
    {
        if (!changed.image.empty() && session == g_watch.session)
        {
            // The reader counts this frame as seen; it was not. A new
            // session makes the next read compare against nothing.
            ++g_watch.session;
        }
        return;
    }
    // A refused or stopped share says so once, where Watch is, rather
    // than leave Watch looking at nothing (spec 032 T021).
    if (refused)
    {
        if (!g_watch.toldRefused)
        {
            g_watch.toldRefused = true;
            showCaptureFailed(g_watch.x, g_watch.y, /*refused=*/true, why);
        }
    }
    else if (got)
    {
        g_watch.toldRefused = false;
    }
    if (!changed.image.empty())
    {
        // Watch mode refreshes continuously; a per-frame toast would be noise.
        hideCaptureStatus();
        // Latest-wins single-slot queue: a burst of changes never backs up.
        Kaiwa::OCR::OCRManager::get().submitCapture(
            std::move(changed.image), changed.x, changed.y, changed.w, changed.h,
            g_strip.enabled ? Kaiwa::OCR::OCRManager::Purpose::Watch : Kaiwa::OCR::OCRManager::Purpose::WatchPopups,
            Settings::SettingsManager::get().getInt("ocr.watch.max_side", 480));
    }
}

/// One tick's look at the region, on the screen-reading thread: the grab (a
/// BitBlt, or a portal that may be waiting on its dialog), the conversion,
/// and the diff over every pixel. All three ran in the frame until
/// 2026-10-06. The frame is submitted from the UI thread, after the answer
/// is checked to be current, so a picture of a region since re-armed never
/// reaches OCR.
void readWatchRegion()
{
    g_watch.reading = true;
    KaiwaUI::WatchTuning::suspendCapture(true);
    const bool confirm = g_stability.pending();
    const uint32_t session = g_watch.session;
    const double threshold = g_watch.diffThreshold;
    const Kaiwa::Platform::Rect area{static_cast<int32_t>(g_watch.x), static_cast<int32_t>(g_watch.y),
                                     static_cast<int32_t>(g_watch.w), static_cast<int32_t>(g_watch.h)};
    const auto safeInt = [](double value, int fallback = 0) -> int32_t
    {
        if (!std::isfinite(value))
        {
            return fallback;
        }
        constexpr double limit = static_cast<double>((std::numeric_limits<int32_t>::max)() / 2);
        return static_cast<int32_t>(std::clamp(value, -limit, limit));
    };
    std::vector<Kaiwa::Platform::Rect> textAreas;
    for (const auto &line : g_strip.sourceLines)
    {
        textAreas.push_back({safeInt(static_cast<double>(line.box.x) - g_watch.x),
                             safeInt(static_cast<double>(line.box.y) - g_watch.y), safeInt(std::ceil(line.box.w)),
                             safeInt(std::ceil(line.box.h))});
    }
    KaiwaUI::ScreenReads::run(
        [session, threshold, area, confirm, textAreas = std::move(textAreas)]
        {
            const auto captureStart = std::chrono::steady_clock::now();
            const bool forceFull = g_watch.forceFullCapture.exchange(false, std::memory_order_acq_rel);
            const Kaiwa::Platform::Image capture = Kaiwa::Platform::ScreenCapture::grab(area);
            const bool got = !capture.empty();
            const bool refused =
                !got && Kaiwa::Platform::ScreenCapture::state() == Kaiwa::Platform::ServiceState::Refused;
            const std::string why = refused ? Kaiwa::Platform::ScreenCapture::lastError() : std::string();
            WatchCapture changed;
            if (got)
            {
                Kaiwa::OCR::Raster::Image frame = Kaiwa::OCR::captureToImage(capture);
                if (!frame.empty() && g_readMemory.needsRecognition(frame, session, textAreas, confirm, threshold))
                {
                    changed.image = std::move(frame);
                    changed.x = g_watch.x;
                    changed.y = g_watch.y;
                    changed.w = g_watch.w;
                    changed.h = g_watch.h;

                    // Once a subtitle line is known, keep a generous vertical
                    // band around it. This lowers detector work on tall game
                    // captures while retaining enough room for subtitle motion
                    // and a second line. A full frame remains the fallback
                    // until the first trusted line is available.
                    // Keep the crop implementation available for benchmark
                    // work, but disable it in the live path until the native
                    // capture crash is resolved. Full-frame OCR is slower but
                    // preserves the user's Watch session.
                    constexpr bool kLiveAdaptiveCrop = false;
                    if (kLiveAdaptiveCrop && !textAreas.empty() && !confirm && !forceFull && frame.channels > 0)
                    {
                        int left = frame.width;
                        int right = 0;
                        int top = frame.height;
                        int bottom = 0;
                        int lineHeight = 0;
                        for (const auto &textArea : textAreas)
                        {
                            // OCR coordinates are external data.  Clamp each
                            // rectangle before combining it; a malformed or
                            // overflowing box must never become a pointer
                            // offset in the crop below.
                            const int x0 = std::clamp(textArea.x, 0, frame.width);
                            const int y0 = std::clamp(textArea.y, 0, frame.height);
                            const int x1 = static_cast<int>(
                                std::clamp(static_cast<long long>(textArea.x) + std::max(0, textArea.width), 0LL,
                                           static_cast<long long>(frame.width)));
                            const int y1 = static_cast<int>(
                                std::clamp(static_cast<long long>(textArea.y) + std::max(0, textArea.height), 0LL,
                                           static_cast<long long>(frame.height)));
                            if (x1 <= x0 || y1 <= y0)
                            {
                                continue;
                            }
                            left = std::min(left, x0);
                            right = std::max(right, x1);
                            top = std::min(top, y0);
                            bottom = std::max(bottom, y1);
                            lineHeight = std::max(lineHeight, y1 - y0);
                        }
                        if (right <= left || bottom <= top)
                        {
                            // No usable trusted box: submit the full frame.
                            // In particular, do not construct an Image with a
                            // zero or negative dimension.
                            left = 0;
                            right = frame.width;
                            top = 0;
                            bottom = frame.height;
                        }
                        const int minimumWidth = static_cast<int>(std::ceil(frame.width * 0.60));
                        const int lineWidth = std::max(1, right - left);
                        const int horizontalMargin = std::max(24, lineWidth / 2);
                        left = std::clamp(left - horizontalMargin, 0, frame.width);
                        right = std::clamp(right + horizontalMargin, 0, frame.width);
                        if (right - left < minimumWidth)
                        {
                            const int centre = (left + right) / 2;
                            left = std::clamp(centre - minimumWidth / 2, 0, frame.width - minimumWidth);
                            right = left + minimumWidth;
                        }
                        const int minimumBand = static_cast<int>(std::ceil(frame.height * 0.45));
                        const int margin = std::max(12, lineHeight * 2);
                        top = std::clamp(top - margin, 0, frame.height);
                        bottom = std::clamp(bottom + margin, 0, frame.height);
                        if (bottom - top < minimumBand)
                        {
                            const int centre = (top + bottom) / 2;
                            top = std::clamp(centre - minimumBand / 2, 0, frame.height - minimumBand);
                            bottom = top + minimumBand;
                        }
                        if (right > left && bottom > top &&
                            (left > 0 || right < frame.width || top > 0 || bottom < frame.height))
                        {
                            Kaiwa::OCR::Raster::Image band(right - left, bottom - top, frame.channels);
                            for (int y = 0; y < band.height; ++y)
                            {
                                const uint8_t *source = frame.row(top + y) + left * frame.channels;
                                std::copy(source, source + band.width * frame.channels, band.row(y));
                            }
                            changed.image = std::move(band);
                            changed.x += left;
                            changed.w = right - left;
                            changed.y += top;
                            changed.h = bottom - top;
                            g_watch.adaptiveCropCount.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                    g_watch.captureCount.fetch_add(1, std::memory_order_relaxed);
                    if (forceFull)
                    {
                        g_watch.fullRetryCount.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            }
            const auto captureEnd = std::chrono::steady_clock::now();
            g_watch.captureMicros.fetch_add(
                static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(captureEnd - captureStart).count()),
                std::memory_order_relaxed);
            // Moved, not copied: the frame's pixels are the image's own now,
            // not a reference-counted cv::Mat (spec 019).
            KaiwaUI::Tasks::post([session, got, refused, why, changed = std::move(changed)]() mutable
                                 { onWatchRead(session, got, refused, why, std::move(changed)); });
        });
}

/// The monitor the watched region sits on, as a rectangle in the same
/// virtual-desktop coordinates the region uses.
KaiwaUI::Strip::Rect screenAround(const KaiwaUI::Strip::Rect &region)
{
    int32_t count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    const float cx = region.x + region.w * 0.5f;
    const float cy = region.y + region.h * 0.5f;
    for (int32_t i = 0; i < count; ++i)
    {
        const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
        int32_t mx = 0, my = 0;
        glfwGetMonitorPos(monitors[i], &mx, &my);
        if (mode == nullptr)
        {
            continue;
        }
        const float x = static_cast<float>(mx);
        const float y = static_cast<float>(my);
        const float w = static_cast<float>(mode->width);
        const float h = static_cast<float>(mode->height);
        if (cx >= x && cx < x + w && cy >= y && cy < y + h)
        {
            return KaiwaUI::Strip::Rect{x, y, w, h};
        }
    }
    // The region's centre is on no monitor (it was dragged off the desk, or
    // a display was unplugged mid-watch). The primary is a defensible
    // answer and placeStrip clamps into whatever it is given.
    GLFWmonitor *primary = glfwGetPrimaryMonitor();
    const GLFWvidmode *mode = primary ? glfwGetVideoMode(primary) : nullptr;
    if (mode == nullptr)
    {
        return KaiwaUI::Strip::Rect{0.0f, 0.0f, 1920.0f, 1080.0f};
    }
    int32_t mx = 0, my = 0;
    glfwGetMonitorPos(primary, &mx, &my);
    return KaiwaUI::Strip::Rect{static_cast<float>(mx), static_cast<float>(my), static_cast<float>(mode->width),
                                static_cast<float>(mode->height)};
}

/// Take the overlay over for the strip: no activation, no frame, and a size
/// floor low enough for one line of text. Not click-through: the window is
/// exactly the strip, so it covers nothing of the video, and the words
/// must be pointable (research R1).
KaiwaUI::HostWindow g_sourceReadings({"KaiwaLens", false, true});

void seizeHost()
{
    if (g_strip.ownsHost)
    {
        return;
    }
    // GLFW exposes no getter for the limits it is holding, so the restore
    // value is the one captureOverlayInit sets rather than one read back.
    // If that constant moves, this one has to move with it - which is why
    // it is named here instead of being written as a bare 640 below.
    g_strip.savedMinW = kOverlayMinW;
    g_strip.savedMinH = kOverlayMinH;
    glfwSetWindowSizeLimits(overlayWindow, 1, 1, GLFW_DONT_CARE, GLFW_DONT_CARE);
    // A card opened from the strip framed the window and made it
    // resizable; the strip is neither.
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_FALSE);

    // FR-002: the video keeps focus. WS_EX_NOACTIVATE is the only thing
    // that makes a window that MOVES every few hundred milliseconds stop
    // stealing activation, and it has to be on the HWND - GLFW has no
    // attribute for it (research R2).
    Kaiwa::Platform::Overlay::setNoActivate(overlayWindow, true);
    g_strip.ownsHost = true;
}

/// Hand the overlay to a word card opened from the strip. The card needs
/// what the strip withholds - activation, a frame, its own size - and
/// the line stays, so returning to Watch shows it again at once instead
/// of waiting for the subtitle to change.
void lendHostToCard()
{
    if (!g_strip.ownsHost)
    {
        return;
    }
    Kaiwa::Platform::Overlay::setNoActivate(overlayWindow, false);
    glfwSetWindowSizeLimits(overlayWindow, g_strip.savedMinW, g_strip.savedMinH, GLFW_DONT_CARE, GLFW_DONT_CARE);
    g_strip.ownsHost = false;
}

/// A word on the strip, pointed at long enough: its card, as a word in
/// the capture popups opens one. Escape comes back to Watch.
void openCardFor(const KaiwaUI::Strip::Token &token, int32_t tokenIndex)
{
    RECORD_CALL();
    if (!SnippetProcessor::get().addSnippet(token.surface, KaiwaUI::Strip::currentLine().text))
    {
        return; // not a Japanese word: no card, and the strip stays
    }
    lendHostToCard();
    g_strip.recolour = true;
    g_strip.cardToken = tokenIndex;
    g_strip.cardLineText = KaiwaUI::Strip::currentLine().text;
    kaiwaLookupReturnMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
    kaiwaCurrentMode.store(KaiwaMode::Lookup, std::memory_order_relaxed);
    LOG_DEBUG("Strip: card for '{}'\n", token.surface);
}

/// A heard sentence's words arrived (spec 066): the unfinished one replaces the
/// unfinished one, a final one joins the transcript. Answers come back in the
/// order they were asked; one that is older than what is shown is dropped.
void applyHearWords(uint32_t asked, bool final, const KaiwaUI::Strip::Line &words)
{
    if (!kaiwaHearSession.load(std::memory_order_relaxed) || asked < g_hear.applied)
    {
        return;
    }
    g_hear.applied = asked;
    Spoken spoken{words.text, words.tokens};
    if (spoken.tokens.empty())
    {
        // Nothing the dictionary knows: the text itself, so it is still readable.
        KaiwaUI::Strip::Token plain;
        plain.surface = words.text;
        spoken.tokens.push_back(std::move(plain));
    }
    if (final)
    {
        g_hear.history.push_back(std::move(spoken));
        while (g_hear.history.size() > 200)
        {
            g_hear.history.pop_front();
        }
        g_hear.hasCurrent = false;
    }
    else
    {
        g_hear.current = std::move(spoken);
        g_hear.hasCurrent = true;
    }
    g_hear.lastLineAt = glfwGetTime();
    g_hear.pinned = false; // new words: the clock starts again
    g_hear.dirty = true;
}

/// The readings of a word, kept: an unfinished sentence is looked up again as
/// it grows, and most of its words are the ones the last lookup had.
decltype(KaiwaUI::Strip::Token::annotations) cachedReadings(const KaiwaUI::Strip::Token &token, const std::string &mode,
                                                            const std::string &coverage)
{
    static std::mutex mutex;
    static std::unordered_map<std::string, decltype(token.annotations)> cache;
    const std::string key =
        token.surface + '\x1f' + token.dictionaryForm + '\x1f' + token.reading + '\x1f' + mode + '\x1f' + coverage;
    {
        const std::lock_guard<std::mutex> lock(mutex);
        if (const auto found = cache.find(key); found != cache.end())
        {
            return found->second;
        }
    }
    auto readings = Nihongo::readingAnnotations(token.surface, token.dictionaryForm, token.reading, mode, coverage);
    const std::lock_guard<std::mutex> lock(mutex);
    if (cache.size() > 2048)
    {
        cache.clear();
    }
    cache.emplace(key, readings);
    return readings;
}

/// Look up the words of what was heard off the UI thread, and show it when
/// they are ready: not before, so the text on screen is never first plain and
/// then rebuilt with its readings, which flickered on every update. An
/// unfinished sentence that a newer line has already replaced is not looked up.
void requestHearWords(const std::string &text, bool final)
{
    const uint32_t asked = ++g_hear.asked;
    const KaiwaUI::FamiliarityRule rule = g_strip.rule;
    const std::string readingMode = g_strip.readingMode;
    const std::string readingCoverage = g_strip.readingCoverage;
    KaiwaUI::Tasks::run(
        [text, final, rule, asked, readingMode, readingCoverage]
        {
            if (!final && asked != g_hear.asked.load(std::memory_order_relaxed))
            {
                return;
            }
            KaiwaUI::Strip::Line words = KaiwaUI::Strip::buildLine(text, KaiwaUI::Watch::tokenize(text), rule,
                                                                   distinctDaysOf, KaiwaUI::Flashcards::isSaved, {});
            for (auto &token : words.tokens)
            {
                token.annotations = cachedReadings(token, readingMode, readingCoverage);
            }
            KaiwaUI::Tasks::post([asked, final, words] { applyHearWords(asked, final, words); });
        });
}

/// The beginning two successive unfinished texts share, cut at a character.
std::string stablePrefix(const std::string &before, const std::string &now)
{
    std::size_t n = 0;
    while (n < before.size() && n < now.size() && before[n] == now[n])
    {
        ++n;
    }
    while (n > 0 && n < now.size() && (static_cast<unsigned char>(now[n]) & 0xC0u) == 0x80u)
    {
        --n;
    }
    return now.substr(0, n);
}

/// The reading strip above whatever came up since: a video that left full
/// screen, a window the learner clicked. Twice a second, and not while a card
/// is open (the card is above the strip and would be covered by it).
void raiseStripOnTop(GLFWwindow *window, double now)
{
    RECORD_CALL();
    if (window == nullptr || now - g_strip.raisedAt < 0.5 ||
        kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
    {
        return;
    }
    g_strip.raisedAt = now;
    Kaiwa::Platform::Overlay::raise(window);
}

/// Draws @p draw and puts a halo round everything it drew: the same vertices
/// again, shifted a little in each direction, in the paper colour and under
/// the originals. The text has no background of its own; the halo keeps it
/// readable over a dark scene and over a light one. Falls back to no halo when
/// the drawing did not stay in one draw command.
void withHalo(float radius, uint32_t textRgb, const std::function<void()> &draw)
{
    ImDrawList *list = ImGui::GetWindowDrawList();
    const int32_t vtxFrom = list->VtxBuffer.Size;
    const int32_t idxFrom = list->IdxBuffer.Size;
    const int32_t cmdsBefore = list->CmdBuffer.Size;
    draw();
    const int32_t vtxCount = list->VtxBuffer.Size - vtxFrom;
    const int32_t idxCount = list->IdxBuffer.Size - idxFrom;
    if (vtxCount <= 0 || idxCount <= 0 || list->CmdBuffer.Size != cmdsBefore)
    {
        return;
    }
    constexpr int32_t kDirections = 8;
    // The learner's colour for every glyph, reading and mark, keeping each one's
    // own alpha (the unfinished sentence stays fainter); the halo is dark round
    // a light colour and light round a dark one.
    const float red = static_cast<float>(textRgb >> 16 & 255u);
    const float green = static_cast<float>(textRgb >> 8 & 255u);
    const float blue = static_cast<float>(textRgb & 255u);
    const bool lightText = 0.299f * red + 0.587f * green + 0.114f * blue > 140.0f;
    const ImU32 halo = lightText ? 0xff101010u : 0xfff0f0f0u;
    const ImU32 ink = (static_cast<ImU32>(textRgb & 255u) << 16) | (textRgb & 0x0000ff00u) |
                      (textRgb >> 16 & 255u); // ABGR, as ImGui packs it
    for (int32_t v = 0; v < vtxCount; ++v)
    {
        ImDrawVert &vertex = list->VtxBuffer[vtxFrom + v];
        vertex.col = (vertex.col & 0xff000000u) | ink;
    }
    const std::size_t total = static_cast<std::size_t>(kDirections) * static_cast<std::size_t>(vtxCount);
    if (static_cast<std::size_t>(list->VtxBuffer.Size) + total > 0xffffu)
    {
        return; // the index type holds no more
    }
    const std::vector<ImDrawIdx> original(list->IdxBuffer.Data + idxFrom, list->IdxBuffer.Data + idxFrom + idxCount);
    std::vector<ImDrawIdx> indices;
    indices.reserve(static_cast<std::size_t>(kDirections * idxCount) + original.size());
    for (int32_t d = 0; d < kDirections; ++d)
    {
        const float angle = 6.2831853f * static_cast<float>(d) / static_cast<float>(kDirections);
        const ImVec2 shift(radius * std::cos(angle), radius * std::sin(angle));
        const int32_t base = list->VtxBuffer.Size;
        for (int32_t v = 0; v < vtxCount; ++v)
        {
            ImDrawVert vertex = list->VtxBuffer[vtxFrom + v];
            vertex.pos.x += shift.x;
            vertex.pos.y += shift.y;
            vertex.col = (vertex.col & 0xff000000u) | (halo & 0x00ffffffu);
            list->VtxBuffer.push_back(vertex);
        }
        for (const ImDrawIdx index : original)
        {
            indices.push_back(static_cast<ImDrawIdx>(base + (static_cast<int32_t>(index) - vtxFrom)));
        }
    }
    indices.insert(indices.end(), original.begin(), original.end());
    list->IdxBuffer.resize(idxFrom);
    for (const ImDrawIdx index : indices)
    {
        list->IdxBuffer.push_back(index);
    }
    list->CmdBuffer.back().ElemCount += static_cast<unsigned int>(kDirections * idxCount);
}

/// The strip's one line from the transcript: the sentences of the page, the
/// unfinished one fainter. When they no longer fit the rectangle at the chosen
/// size, the oldest sentences leave while the newest fitting suffix remains;
/// a sentence too tall for the rectangle alone turns pages of its own. Inside
/// an ImGui frame, since it measures.
void composeHear()
{
    const float width = static_cast<float>(g_hear.w);
    const float height = static_cast<float>(g_hear.h);
    const auto build = [](std::size_t from)
    {
        KaiwaUI::Strip::Line line;
        line.fontSize = g_hear.fontPx;
        line.showTranslation = false;
        line.maxRows = 64;
        const auto add = [&line](const Spoken &spoken, bool dim)
        {
            if (!line.tokens.empty())
            {
                KaiwaUI::Strip::Token gap;
                gap.surface = "\xe3\x80\x80"; // a full-width space between sentences
                line.tokens.push_back(std::move(gap));
                line.text += ' ';
            }
            line.text += spoken.text;
            for (KaiwaUI::Strip::Token token : spoken.tokens)
            {
                token.dim = dim;
                line.tokens.push_back(std::move(token));
            }
        };
        for (std::size_t i = from; i < g_hear.history.size(); ++i)
        {
            add(g_hear.history[i], false);
        }
        if (g_hear.hasCurrent)
        {
            add(g_hear.current, true);
        }
        return line;
    };
    // The oldest sentences that must go for the rest to fit: the fewest, found
    // by halving (a line holds fewer rows the fewer sentences it has), not by
    // building the whole line again for each one dropped.
    const auto fits = [&](std::size_t from) { return KaiwaUI::Strip::desiredSize(build(from), width).h <= height; };
    const std::size_t low = KaiwaUI::HearLayout::oldestKept(g_hear.history.size(), fits);
    // Keep the newest suffix that fits. When a partial sentence is present,
    // dropping the whole history makes a two-line Hear area look like a
    // one-line area: every update clears the first row before the second can
    // be used. The binary search already found the smallest fitting suffix.
    std::size_t dropped = 0;
    if (low > 0)
    {
        dropped = low;
    }
    KaiwaUI::Strip::Line line = build(dropped);
    g_hear.history.erase(g_hear.history.begin(), g_hear.history.begin() + static_cast<std::ptrdiff_t>(dropped));
    if (!line.tokens.empty() && KaiwaUI::Strip::desiredSize(line, width).h > height)
    {
        // A sentence taller than the area on its own (a long run of talk is
        // one sentence until the recognizer cuts it): it turns its own pages,
        // and the page with its newest words is shown, rather than running on
        // below the area.
        const auto fitsFrom = [&](std::size_t start, std::size_t count)
        {
            KaiwaUI::Strip::Line page = line;
            page.tokens.assign(line.tokens.begin() + static_cast<std::ptrdiff_t>(start),
                               line.tokens.begin() + static_cast<std::ptrdiff_t>(start + count));
            return KaiwaUI::Strip::desiredSize(page, width).h <= height;
        };
        std::size_t start = 0;
        while (start < line.tokens.size() && !fitsFrom(start, line.tokens.size() - start))
        {
            std::size_t most = 1; // a page holds at least one word
            std::size_t over = line.tokens.size() - start;
            while (most + 1 < over)
            {
                const std::size_t middle = most + (over - most) / 2;
                (fitsFrom(start, middle) ? most : over) = middle;
            }
            start += most;
        }
        line.tokens.erase(line.tokens.begin(), line.tokens.begin() + static_cast<std::ptrdiff_t>(start));
        line.text.clear();
        for (const KaiwaUI::Strip::Token &token : line.tokens)
        {
            line.text += token.surface;
        }
    }
    if (line.tokens.empty())
    {
        KaiwaUI::Strip::clearLine();
        return;
    }
    KaiwaUI::Strip::setLine(std::move(line));
}

void clearHear()
{
    g_hear.lastPartial.clear();
    g_hear.shownPartial.clear();
    g_hear.history.clear();
    g_hear.hasCurrent = false;
    g_hear.applied = g_hear.asked; // answers still on their way belong to text that is gone
    g_hear.dirty = false;
    g_hear.rendered = false;
    KaiwaUI::Strip::clearLine();
}

/// Hear's text lives in a window of its own, never in the one the word card
/// uses (spec 066): opening a card used to take the main window for the card
/// and the text went with it. This one is borderless, topmost and never
/// activated, so the video keeps its focus, and it is drawn every frame Hear
/// is on, with a card open as well.
KaiwaUI::HostWindow g_hearHost({"KaiwaLens", false, false});

/// Watch and Hear may deliberately occupy the same screen rectangle.  On
/// capture backends which cannot exclude a layered window (notably the
/// Windows BitBlt fallback), OCR can see the transcript that KaiwaLens has
/// just painted and feed it back into Watch.  Do not discard arbitrary text
/// in the overlap: the original subtitle may be underneath it.  Suppress only
/// an exact (or harmlessly boundary-different) match for a sentence that Hear
/// is currently rendering. This deliberately does not require window
/// visibility or geometry: the capture and UI frames are asynchronous.
bool isHearOverlayResult(const Recognised &observed)
{
    if (!kaiwaHearSession.load(std::memory_order_relaxed) || observed.text.empty())
    {
        return false;
    }
    const auto compact = [](const std::string &text)
    {
        std::string result;
        result.reserve(text.size());
        for (const unsigned char ch : text)
        {
            if (ch > 0x20)
            {
                result.push_back(static_cast<char>(ch));
            }
        }
        return result;
    };
    const std::string text = compact(observed.text);
    if (text.empty())
    {
        return false;
    }
    // If the learner placed Hear over Watch's source rectangle, there is no
    // compositor-independent way for BitBlt to distinguish the transcript
    // from the pixels underneath it. When every detected box is inside that
    // overlap, prefer a blank Watch observation over adding readings to Hear.
    const double areaOverlapW =
        std::max(0.0, std::min(g_watch.x + g_watch.w, g_hear.x + g_hear.w) - std::max(g_watch.x, g_hear.x));
    const double areaOverlapH =
        std::max(0.0, std::min(g_watch.y + g_watch.h, g_hear.y + g_hear.h) - std::max(g_watch.y, g_hear.y));
    if (areaOverlapW > 0.0 && areaOverlapH > 0.0 && !observed.sourceLines.empty())
    {
        const auto inHear = [](const KaiwaUI::Strip::Rect &box)
        {
            const double x = static_cast<double>(box.x);
            const double y = static_cast<double>(box.y);
            const double width = static_cast<double>(box.w);
            const double height = static_cast<double>(box.h);
            return std::min(x + width, g_hear.x + g_hear.w) > std::max(x, g_hear.x) &&
                   std::min(y + height, g_hear.y + g_hear.h) > std::max(y, g_hear.y);
        };
        if (std::all_of(observed.sourceLines.begin(), observed.sourceLines.end(),
                        [&](const auto &line) { return inHear(line.box); }))
        {
            return true;
        }
    }
    const auto matches = [&](const std::string &candidate)
    {
        const std::string other = compact(candidate);
        if (other.empty())
        {
            return false;
        }
        // OCR can insert spaces or a trailing punctuation mark around a
        // transcript. Exact compact equality is preferred; a long one-sided
        // containment also covers those harmless boundary differences.
        return text == other ||
               (other.size() >= 6 && ((text.size() >= other.size() * 8 / 10 && text.find(other) != std::string::npos) ||
                                      (other.size() >= text.size() * 8 / 10 && other.find(text) != std::string::npos)));
    };
    if (matches(g_hear.current.text))
    {
        return true;
    }
    for (const auto &line : g_hear.history)
    {
        if (matches(line.text))
        {
            return true;
        }
    }
    return false;
}

/// What hearing could not do, said where Watch is, once for each change: a
/// strip that waits for speech which is not coming would otherwise look
/// broken, and silence is the one answer that tells nobody what to do
/// (constitution IV). The detail is the application, the model or the
/// system's own words.
void sayHearingStatus()
{
    const KaiwaUI::WatchHearing::Status status = KaiwaUI::WatchHearing::status();
    if (status.key == g_watch.toldHearing)
    {
        return;
    }
    g_watch.toldHearing = status.key;
    const bool problem = status.key == KaiwaUI::Text::key("watch.hearing.no_application") ||
                         status.key == KaiwaUI::Text::key("watch.hearing.permission") ||
                         status.key == KaiwaUI::Text::key("watch.hearing.unsupported") ||
                         status.key == KaiwaUI::Text::key("watch.hearing.failed") ||
                         status.key == KaiwaUI::Text::key("watch.hearing.no_model");
    LOG_INFO("Hearing: {} {}\n", status.key, status.detail);
    withdrawHearingToast(); // the problem it said is over, or replaced below
    if (problem)
    {
        g_watch.hearingToast = KaiwaUI::Text::fill(status.key, {{"detail", status.detail}});
        CaptureToast::show(g_watch.hearingToast, /*error=*/true, static_cast<int32_t>(g_watch.x),
                           static_cast<int32_t>(g_watch.y));
    }
}

#endif
} // namespace

bool stepWatchWord(int32_t step)
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    const auto &line = KaiwaUI::Strip::currentLine();
    if (line.text.empty() || line.text != g_strip.cardLineText || line.tokens.empty())
    {
        return false;
    }

    const int32_t count = static_cast<int32_t>(line.tokens.size());
    const int32_t direction = step < 0 ? -1 : 1;
    int32_t at = g_strip.cardToken;
    if (at < 0 || at >= count)
    {
        at = direction > 0 ? -1 : count;
    }
    for (int32_t i = 1; i <= count; ++i)
    {
        const int32_t index = ((at + direction * i) % count + count) % count;
        if (!PopupInteraction::isWord(line.tokens[static_cast<std::size_t>(index)].surface))
        {
            continue;
        }
        g_strip.cardToken = index;
        openCardFor(line.tokens[static_cast<std::size_t>(index)], index);
        LOG_INFO("Strip: step -> '{}'\n", line.tokens[static_cast<std::size_t>(index)].surface);
        return true;
    }
#else
    (void)step;
#endif
    return false;
}

void holdWatch()
{
    RECORD_CALL();
    // Watch ends only on its own hotkey (kaiwaWatchOn). Escape, a dismissed
    // popup, a closed card, Settings, the dictionary, grammar or Anki all
    // return to Idle, the way they always have; while Watch is on, Idle is
    // Watch.
    if ((kaiwaWatchOn.load(std::memory_order_relaxed) || kaiwaHearSession.load(std::memory_order_relaxed)) &&
        kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle)
    {
        kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
    }
}

void setWatchRegion(double x, double y, double w, double h)
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    Kaiwa::OCR::OCRManager::get().cancel();
#endif
    g_watch.x = x;
    g_watch.y = y;
    g_watch.w = w;
    g_watch.h = h;
    g_watch.lastCaptureTime = 0.0; // capture immediately on the first tick
    g_watch.forceFullCapture.store(false, std::memory_order_relaxed);
    g_watch.captureCount.store(0, std::memory_order_relaxed);
    g_watch.adaptiveCropCount.store(0, std::memory_order_relaxed);
    g_watch.fullRetryCount.store(0, std::memory_order_relaxed);
    g_watch.blankResultCount.store(0, std::memory_order_relaxed);
    g_watch.captureMicros.store(0, std::memory_order_relaxed);
    g_watch.metricsAt = 0.0;
#ifdef KAIWA_HAS_PADDLEOCR
    g_strip.dismissed = false;
#endif
    g_watchEscape.store(false, std::memory_order_relaxed);
    g_watch.toldHearing.clear();
    withdrawHearingToast(); // a problem with the last area is not one with this
    // A new watch: the reader forgets the last frame it compared against
    // (it owns that frame; this is how it hears), and a read still out
    // for the old region is dropped when it lands.
    ++g_watch.session;

    // Read the tuning once per watch session — not per frame (settings reads
    // walk a locked YAML tree).
    const auto &settings = Settings::SettingsManager::get();
    // Capture frequently; unchanged frames are rejected before OCR, so this
    // improves subtitle reaction time without multiplying inference load.
    g_watch.intervalSec = settings.getInt("ocr.watch.interval_ms", 100) / 1000.0;
    g_stability.reset();
    g_watch.diffThreshold = static_cast<double>(settings.getFloat("ocr.watch.diff_threshold", 2.0f));

#ifdef KAIWA_HAS_PADDLEOCR
    // Seeded here and re-read on every capture tick, so it can be changed
    // while Watch is running (FR-003).
    g_strip.enabled = settings.getBool("strip.enabled", true);
    g_strip.rule.learningDays = settings.getInt("strip.familiarity.learning_days", 2);
    g_strip.rule.knownDays = settings.getInt("strip.familiarity.known_days", 5);
    g_strip.lastText.clear();
    g_strip.readingMode = settings.getString("strip.reading_mode", "kana");
    g_strip.readingCoverage = settings.getString("strip.reading_coverage", "kanji");
    g_strip.onSubtitles = settings.getBool("strip.on_subtitles", false);
    g_strip.sourceLines.clear();
    KaiwaUI::Strip::clearLine();
    if (kaiwaHearSession.load(std::memory_order_relaxed))
    {
        g_hear.dirty = true;
    }
    LOG_INFO("Watch presentation: {}\n", g_strip.enabled ? "reading strip" : "popups (strip.enabled=false)");
#endif

    LOG_INFO("Watch zone armed: ({:.0f},{:.0f}) {:.0f}x{:.0f}, interval {:.0f}ms, threshold {:.1f}\n", x, y, w, h,
             g_watch.intervalSec * 1000.0, g_watch.diffThreshold);
}

float hearCardOpacity()
{
    RECORD_CALL();
    if (!kaiwaHearSession.load(std::memory_order_relaxed))
    {
        return 1.0f;
    }
    return std::clamp(Settings::SettingsManager::get().getFloat("hear.card_opacity", 0.65f), 0.3f, 1.0f);
}

void stopHearOnly()
{
    RECORD_CALL();
    withdrawHearingToast();
#ifdef KAIWA_HAS_PADDLEOCR
    g_hearHost.hide();
    g_hear.lastPartial.clear();
    g_hear.shownPartial.clear();
    g_hear.history.clear();
    g_hear.current = {};
    g_hear.hasCurrent = false;
    g_hear.dirty = false;
    g_hear.placed = false;
    g_hear.hoverToken = -1;
    g_hear.cardOpened = false;
#endif
}

void releaseHear()
{
    RECORD_CALL();
    withdrawHearingToast();
#ifdef KAIWA_HAS_PADDLEOCR
    g_hearHost.hide();
    clearHear();
    g_hear.placed = false;
    g_hear.hoverToken = -1;
#endif
}

void shutdownHear()
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    g_hearHost.destroy();
#endif
}

void drawKaiwa_hearWindow()
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    if (g_hear.w < 1.0 || g_hear.h < 1.0)
    {
        g_hearHost.hide();
        return;
    }
    // Watch and Hear share the strip renderer but have independent content.
    // Watch runs first in the frame, so restore Hear's transcript before its
    // host draws whenever both sessions are active.
    if (kaiwaWatchOn.load(std::memory_order_relaxed))
    {
        g_hear.dirty = true;
    }
    const double now = glfwGetTime();
    if (now - g_watch.metricsAt >= 10.0)
    {
        g_watch.metricsAt = now;
        const uint64_t captures = g_watch.captureCount.load(std::memory_order_relaxed);
        const uint64_t crop = g_watch.adaptiveCropCount.load(std::memory_order_relaxed);
        const uint64_t retry = g_watch.fullRetryCount.load(std::memory_order_relaxed);
        const uint64_t blank = g_watch.blankResultCount.load(std::memory_order_relaxed);
        const uint64_t micros = g_watch.captureMicros.load(std::memory_order_relaxed);
        LOG_INFO("Watch metrics: captures={} adaptive_crops={} full_retries={} blank_crops={} capture_avg_ms={:.2f}\n",
                 captures, crop, retry, blank, captures ? static_cast<double>(micros) / captures / 1000.0 : 0.0);
    }
    // The settings follow Hear's window as it is changed; read twice a second,
    // not every frame (a read walks a locked tree).
    if (now - g_hear.settingsAt >= 0.5)
    {
        g_hear.settingsAt = now;
        const auto &settings = Settings::SettingsManager::get();
        const float fontPx = std::clamp(settings.getFloat("hear.font_px", 32.0f), 12.0f, 96.0f);
        const auto textRgb = static_cast<uint32_t>(settings.getInt("hear.text_color", 0xffffff)) & 0xffffffu;
        if (textRgb != g_hear.textRgb)
        {
            g_hear.textRgb = textRgb;
            g_hear.rendered = false;
        }
        g_hear.lineSeconds =
            static_cast<double>(std::clamp(settings.getFloat("hear.line_seconds", 12.0f), 2.0f, 120.0f));
        if (fontPx != g_hear.fontPx)
        {
            g_hear.fontPx = fontPx;
            g_hear.dirty = true; // composed again at the new size
        }
        g_strip.rule.learningDays = settings.getInt("strip.familiarity.learning_days", 2);
        g_strip.rule.knownDays = settings.getInt("strip.familiarity.known_days", 5);
        g_strip.readingMode = settings.getString("strip.reading_mode", "kana");
        g_strip.readingCoverage = settings.getString("strip.reading_coverage", "kanji");
    }
    // What was heard goes to the transcript, a card open or not.
    for (auto &line : KaiwaUI::WatchHearing::takeLines())
    {
        if (line.final)
        {
            g_hear.lastPartial.clear();
            g_hear.shownPartial.clear();
            requestHearWords(line.text, true);
            continue;
        }
        // The recognizer revises the end of what it has heard as more comes in
        // ("足してみた" became "足してんだ"). The beginning two updates in a row
        // agree on is shown, so a word that appears does not retract; the end
        // follows an update later, and the final line settles the rest. What
        // is shown never shrinks to a shorter agreement ("鉄のは何も言えない"
        // stayed, not "鉄"), and when two updates agree on nothing at all (the
        // start revised on every update, "もうそがつけない" against
        // "嘘がつけるのは") the newest is shown: holding out for agreement put
        // nothing on screen until the final line, and Hear looked stopped
        // (the owner's report, 2026-10-21).
        const std::string stable = stablePrefix(g_hear.lastPartial, line.text);
        g_hear.lastPartial = line.text;
        const std::string next = stable.empty() ? line.text : stable;
        if (g_hear.shownPartial.rfind(next, 0) != 0)
        {
            g_hear.shownPartial = next;
            requestHearWords(next, false);
        }
    }
    sayHearingStatus();
    g_strip.recolour = false;

    // The speech engine is loading (seconds): three dots pulse in the area, so
    // the learner can tell it is coming up and not broken.
    const bool starting = KaiwaUI::WatchHearing::status().key == KaiwaUI::Text::key("watch.hearing.starting");
    // Escape clears the subtitles and Hear goes on. Any other key or a click
    // keeps them (the video was paused to read them) until the next words.
    // Otherwise they go after a while of silence.
    const bool shown = !g_hear.history.empty() || g_hear.hasCurrent;
    if (g_hearEscape.exchange(false, std::memory_order_relaxed))
    {
        clearHear();
        g_hear.pinned = false;
    }
    else if (g_hearInput.exchange(false, std::memory_order_relaxed) && shown)
    {
        g_hear.pinned = true;
    }
    else if (shown && !g_hear.pinned && now - g_hear.lastLineAt > g_hear.lineSeconds)
    {
        clearHear();
    }
    // Nothing is heard yet: nothing to show. What was heard stays until the
    // page is full, Hear ends, or the silence above takes it.
    if (g_hear.history.empty() && !g_hear.hasCurrent && !starting)
    {
        if (g_hearHost.visible())
        {
            g_hearHost.hide();
        }
        return;
    }
    if (!g_hearHost.create())
    {
        return;
    }
    if (!g_hear.placed)
    {
        // Exactly where the learner put it.
        g_hearHost.place(static_cast<int32_t>(g_hear.x), static_cast<int32_t>(g_hear.y), static_cast<int32_t>(g_hear.w),
                         static_cast<int32_t>(g_hear.h));
        g_hear.placed = true;
    }
    if (!g_hearHost.visible())
    {
        g_hearHost.show();
        g_hear.rendered = false;
    }
    // Do not apply WDA_EXCLUDEFROMCAPTURE here: that policy is global and
    // would also hide Hear from Snipping Tool, OBS, and user screenshots. The
    // Windows BitBlt Watch path is protected by the exact-text filter in
    // onWatchRead(); capture backends with per-window exclusion can add that
    // policy later without changing the presentation window.
    Kaiwa::Platform::Overlay::excludeFromCapture(g_hearHost.window(), false);
    // On top of whatever came up since: a video that left full screen, a
    // window the learner clicked. Twice a second, and not while a card is open
    // (the card is above the text, and would be covered by it).
    if (now - g_hear.raisedAt >= 0.5 && kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Lookup)
    {
        g_hear.raisedAt = now;
        g_hearHost.raise();
    }
    KaiwaUI::Strip::Hover hover;
    const KaiwaPalette &palette = kaiwaTheme();
    // Drawn when the content changed, when the pointer is over the area (a word
    // may be pointed at), and every half second in between (a theme change, a
    // window that was covered); not on every frame of the application. A
    // system that cannot say where the pointer is draws every frame.
    const auto pointer = Kaiwa::Platform::Display::pointer();
    const bool pointerOver = !pointer || (pointer->first >= g_hear.x && pointer->first < g_hear.x + g_hear.w &&
                                          pointer->second >= g_hear.y && pointer->second < g_hear.y + g_hear.h);
    if (g_hear.dirty || pointerOver || !g_hear.rendered || starting || now - g_hear.drawnAt >= 0.5)
    {
        g_hear.rendered = true;
        g_hear.drawnAt = now;
        g_hearHost.frame(
            [&]
            {
                if (g_hear.dirty)
                {
                    g_hear.dirty = false;
                    composeHear(); // measured with this window's own font
                }
                ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
                ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
                ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
                const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                               ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoScrollbar;
                if (ImGui::Begin("##KaiwaHearStrip", nullptr, flags))
                {
                    if (KaiwaUI::Strip::hasLine())
                    {
                        withHalo(std::max(1.5f, g_hear.fontPx / 16.0f), g_hear.textRgb,
                                 [&] { hover = KaiwaUI::Strip::draw(); });
                    }
                    else if (starting)
                    {
                        // One dot after another grows and fades, in the text's colour over a dark rim.
                        const float radius = std::max(4.0f, g_hear.fontPx * 0.16f);
                        const float tick = static_cast<float>(now * 2.4);
                        const ImU32 rgb =
                            IM_COL32(g_hear.textRgb >> 16 & 255u, g_hear.textRgb >> 8 & 255u, g_hear.textRgb & 255u, 0);
                        ImDrawList *dots = ImGui::GetWindowDrawList();
                        for (int32_t i = 0; i < 3; ++i)
                        {
                            const float phase = 0.5f + 0.5f * std::sin(tick * 3.14159f - static_cast<float>(i) * 1.1f);
                            const ImVec2 centre(radius * 2.0f + static_cast<float>(i) * radius * 3.4f,
                                                g_hear.fontPx * 0.8f);
                            const float size = radius * (0.55f + 0.45f * phase);
                            dots->AddCircleFilled(centre, size + 1.5f,
                                                  IM_COL32(16, 16, 16, static_cast<int>(200.0f * phase)));
                            dots->AddCircleFilled(centre, size,
                                                  rgb | (static_cast<ImU32>(255.0f * (0.35f + 0.65f * phase)) << 24));
                        }
                    }
                }
                ImGui::End();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
            },
            ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    }

    // A card for the word the pointer rests on, as the strip in Watch opens one.
    if (hover.token != g_hear.hoverToken)
    {
        g_hear.hoverToken = hover.token;
        g_hear.hoverSince = now;
        g_hear.cardOpened = false;
    }
    const auto &tokens = KaiwaUI::Strip::currentLine().tokens;
    if (hover.token >= 0 && hover.token < static_cast<int32_t>(tokens.size()) && !g_hear.cardOpened &&
        now - g_hear.hoverSince >= kCardDwellSec)
    {
        g_hear.cardOpened = true;
        openCardFor(tokens[static_cast<std::size_t>(hover.token)], hover.token);
    }
#endif
}

void noteWatchEscape()
{
    RECORD_CALL();
    g_watchEscape.store(true, std::memory_order_relaxed);
}

void noteHearEscape()
{
    RECORD_CALL();
    g_hearEscape.store(true, std::memory_order_relaxed);
}

void noteHearInput()
{
    RECORD_CALL();
    g_hearInput.store(true, std::memory_order_relaxed);
}

void setHearArea(double x, double y, double w, double h)
{
    RECORD_CALL();
    g_hear.x = x;
    g_hear.y = y;
    g_hear.w = w;
    g_hear.h = h;

    const auto &settings = Settings::SettingsManager::get();
    g_hear.fontPx = std::clamp(settings.getFloat("hear.font_px", 32.0f), 12.0f, 96.0f);
    g_hear.textRgb = static_cast<uint32_t>(settings.getInt("hear.text_color", 0xffffff)) & 0xffffffu;
    g_hear.lineSeconds = static_cast<double>(std::clamp(settings.getFloat("hear.line_seconds", 12.0f), 2.0f, 120.0f));
    g_hear.lastLineAt = glfwGetTime();
    g_hear.pinned = false;
    g_hearEscape.store(false, std::memory_order_relaxed);
    g_hearInput.store(false, std::memory_order_relaxed);
    g_hear.history.clear();
    g_hear.hasCurrent = false;
    g_hear.applied = g_hear.asked;
    g_hear.dirty = false;
    g_hear.placed = false; // the host goes on the new area
    g_hear.settingsAt = 0.0;

#ifdef KAIWA_HAS_PADDLEOCR
    // Hear is the reading strip's, at the learner's rectangle: always the
    // strip (never Watch's popups), and no readings drawn over a screen.
    const bool watchAlreadyRunning = kaiwaWatchOn.load(std::memory_order_relaxed);
    if (!watchAlreadyRunning)
    {
        g_strip.enabled = true;
        g_strip.rule.learningDays = settings.getInt("strip.familiarity.learning_days", 2);
        g_strip.rule.knownDays = settings.getInt("strip.familiarity.known_days", 5);
        g_strip.lastText.clear();
    }
    g_strip.readingMode = settings.getString("strip.reading_mode", "kana");
    g_strip.readingCoverage = settings.getString("strip.reading_coverage", "kanji");
    if (!watchAlreadyRunning)
    {
        g_strip.onSubtitles = false;
        g_strip.sourceLines.clear();
        KaiwaUI::Strip::clearLine();
    }
#endif
    // Hearing starts with Hear, by the learner's hotkey, and with nothing
    // else (spec 065 FR-013); it returns at once, its start-up is on its
    // own thread.
    KaiwaUI::WatchHearing::begin(
        {static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(w), static_cast<int32_t>(h)});
    LOG_INFO("Hear area armed: ({:.0f},{:.0f}) {:.0f}x{:.0f}, text {:.0f} px\n", x, y, w, h, g_hear.fontPx);
}

void drawHearSelectionPreview(float x, float y, float w, float h)
{
    RECORD_CALL();
    // Show the same vertical cost as Hear's strip. Furigana is above the base
    // glyphs, so a preview made from kana alone falsely promised two rows in
    // an area that could only hold one annotated row.
    const auto &settings = Settings::SettingsManager::get();
    const float px = std::clamp(settings.getFloat("hear.font_px", 32.0f), 12.0f, 96.0f);
    const std::string readingMode = settings.getString("strip.reading_mode", "kana");
    const bool readings = readingMode != "off";
    ImFont *font = ImGui::GetFont();
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    // The strip's own numbers: a preview with its own promised rows the strip
    // could not show (no padding, a narrower gap, less room without readings).
    const KaiwaUI::Strip::Metrics strip = KaiwaUI::Strip::metrics(px);
    const float rubySize = px * strip.rubyScale;
    const float rowHeight = strip.rowHeight;
    struct SampleWord
    {
        const char *surface;
        const char *reading;
    };
    const char *firstReading = readingMode == "romaji" ? "nihongo" : readingMode == "kiriji" ? "нихонго" : "にほんご";
    const char *secondReading = readingMode == "romaji" ? "benkyou" : readingMode == "kiriji" ? "бэнкё:" : "べんきょう";
    const SampleWord sample[] = {{"日本語", firstReading}, {"を", ""}, {"勉強", secondReading}, {"しています", ""}};
    std::vector<float> cells;
    for (const SampleWord &word : sample)
    {
        const float baseWidth = font->CalcTextSizeA(px, FLT_MAX, 0.0f, word.surface).x;
        const float rubyWidth = readings ? font->CalcTextSizeA(rubySize, FLT_MAX, 0.0f, word.reading).x : 0.0f;
        cells.push_back(std::max(baseWidth, rubyWidth));
    }
    const KaiwaUI::HearLayout::PreviewFit fit =
        KaiwaUI::HearLayout::previewFit(cells, strip.tokenGap, rowHeight, strip.padX, strip.padY, w, h);
    const int32_t columns = fit.columns;
    const int32_t rows = fit.rows;
    draw->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(20, 20, 24, 235));
    draw->PushClipRect(ImVec2(x, y), ImVec2(x + w, y + h), true);
    for (int32_t row = 0; row < rows && columns > 0; ++row)
    {
        float cursor = x + strip.padX;
        // The glyphs sit at the foot of the row, their reading's room above.
        const float baseY = y + strip.padY + static_cast<float>(row + 1) * rowHeight - px;
        for (int32_t column = 0; column < columns; ++column)
        {
            const SampleWord &word = sample[column % (sizeof(sample) / sizeof(sample[0]))];
            const float baseWidth = font->CalcTextSizeA(px, FLT_MAX, 0.0f, word.surface).x;
            const float rubyWidth = readings ? font->CalcTextSizeA(rubySize, FLT_MAX, 0.0f, word.reading).x : 0.0f;
            const float cellWidth = std::max(baseWidth, rubyWidth);
            if (readings && rubyWidth > 0.0f)
            {
                draw->AddText(font, rubySize, ImVec2(cursor + (cellWidth - rubyWidth) * 0.5f, baseY - rubySize - 1.0f),
                              IM_COL32(180, 220, 255, 255), word.reading);
            }
            draw->AddText(font, px, ImVec2(cursor + (cellWidth - baseWidth) * 0.5f, baseY),
                          IM_COL32(240, 240, 240, 255), word.surface);
            cursor += cellWidth + strip.tokenGap;
        }
    }
    draw->PopClipRect();
    // What fits, said where it is seen; or that nothing does.
    const std::string note = rows >= 1 && columns >= 4
                                 ? KaiwaUI::Text::fill("hear.capacity", {{"columns", std::to_string(columns)},
                                                                         {"rows", std::to_string(rows)}})
                                 : std::string(KaiwaUI::Text::tr("hear.too_small"));
    draw->AddText(ImVec2(x + 4.0f, y + h + 4.0f),
                  rows >= 1 && columns >= 4 ? IM_COL32(255, 255, 255, 230) : IM_COL32(255, 100, 100, 255),
                  note.c_str());
}

void releaseWatchStrip()
{
    withdrawHearingToast();
#ifdef KAIWA_HAS_PADDLEOCR
    g_sourceReadings.destroy();
    if (!g_strip.ownsHost)
    {
        return;
    }
    RECORD_CALL();
    Kaiwa::Platform::Overlay::setNoActivate(overlayWindow, false);
    glfwSetWindowSizeLimits(overlayWindow, g_strip.savedMinW, g_strip.savedMinH, GLFW_DONT_CARE, GLFW_DONT_CARE);

    // Back to the monitor-sized surface every other mode in this shell
    // expects. Leaving it strip-sized would hand the next window a 40px
    // tall viewport, which is how a fixed layout becomes an empty screen.
    const OverlayBounds bounds = overlayBounds();
    if (bounds.width > 0 && bounds.height > 0)
    {
        glfwSetWindowPos(overlayWindow, bounds.x, bounds.y);
        glfwSetWindowSize(overlayWindow, bounds.width - 1, bounds.height - 1);
    }
    glfwSetWindowOpacity(overlayWindow, 0.0f);
    KaiwaUI::Strip::clearLine();
    g_strip.lastText.clear();
    g_strip.ownsHost = false;
    LOG_DEBUG("Watch strip released; overlay restored to monitor size\n");
#endif
}

void requestWatchScreenshot()
{
    RECORD_CALL();
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Watch || g_watch.w < 1 || g_watch.h < 1)
    {
        CaptureToast::show(KaiwaUI::Text::fill("capture.watch_screenshot.start_watch",
                                               {{"shortcut", shownShortcut(Settings::SettingsManager::get().getString(
                                                                 "hotkeys.watch", "Ctrl+Alt+W"))}}),
                           true, 24, 24, 4.0f);
        return;
    }
    if (!g_screenshot.busy)
    {
        g_screenshot.requested = true;
        g_screenshot.overlay = {};
    }
}

void finishWatchScreenshot()
{
    RECORD_CALL();
    if (!g_screenshot.requested)
    {
        return;
    }
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Watch)
    {
        g_screenshot.requested = false;
        g_screenshot.overlay = {};
        return;
    }
#ifdef KAIWA_HAS_PADDLEOCR
    if (g_strip.onSubtitles && g_watch.reading && g_sourceReadings.window() != nullptr &&
        !KaiwaUI::Strip::sourceReadingsExcludedFromCapture(g_sourceReadings.window()))
    {
        return;
    }
#endif
    const Kaiwa::Platform::Rect region{static_cast<int32_t>(g_watch.x), static_cast<int32_t>(g_watch.y),
                                       static_cast<int32_t>(g_watch.w), static_cast<int32_t>(g_watch.h)};
    auto overlay = std::move(g_screenshot.overlay);
    const auto area = KaiwaUI::WatchScreenshot::bounds(region, overlay);
    const auto ticks =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    const auto file = Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::State) / "screenshots" /
                      ("watch-" + std::to_string(ticks) + ".png");
    const auto utf8 = file.u8string();
    const std::string displayPath(utf8.begin(), utf8.end());
    g_screenshot.requested = false;
    g_screenshot.busy = true;
    KaiwaUI::WatchTuning::suspendCapture(true);
#ifdef KAIWA_HAS_PADDLEOCR
    if (g_sourceReadings.visible() && !KaiwaUI::Strip::sourceReadingsExcludedFromCapture(g_sourceReadings.window()))
    {
        g_sourceReadings.hide();
    }
#endif
    KaiwaUI::ScreenReads::run(
        [area, overlay = std::move(overlay), file, displayPath]
        {
            bool saved = false;
            try
            {
                auto image = Kaiwa::Platform::ScreenCapture::grab(area);
                if (!image.empty())
                {
                    KaiwaUI::WatchScreenshot::composite(image, overlay);
                    saved = KaiwaUI::WatchScreenshot::writePng(file, image);
                }
            }
            catch (const std::exception &error)
            {
                LOG_ERROR("Watch screenshot: {}\n", error.what());
            }
            LOG_INFO("Watch screenshot {}: {} ({}x{})\n", saved ? "saved" : "failed", displayPath, area.width,
                     area.height);
            KaiwaUI::Tasks::post(
                [saved, displayPath, area]
                {
                    g_screenshot.busy = false;
                    KaiwaUI::WatchTuning::suspendCapture(g_watch.reading);
                    const auto text =
                        saved ? KaiwaUI::Text::fill("capture.watch_screenshot.saved", {{"path", displayPath}})
                              : std::string(KaiwaUI::Text::tr("capture.watch_screenshot.failed"));
                    CaptureToast::show(text, !saved, area.x, area.y, 4.0f);
                });
        });
}

void hideWatchReadingOverlay()
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    g_sourceReadings.hide();
#endif
}

bool watchReadingsStayBehindCard()
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    return kaiwaWatchOn.load(std::memory_order_relaxed) && !kaiwaHearSession.load(std::memory_order_relaxed) &&
           kaiwaLookupReturnMode.load(std::memory_order_relaxed) == KaiwaMode::Watch && g_strip.enabled &&
           g_strip.onSubtitles;
#else
    return false;
#endif
}

void drawKaiwa_watchWindow()
{
    RECORD_CALL();
    if (!kaiwaWatchOn.load(std::memory_order_relaxed) &&
        kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Lookup)
    {
        if (glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH) == GLFW_FALSE)
        {
            glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
        }
        if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
        {
            glfwSetWindowOpacity(overlayWindow, 0.0f);
        }
        return;
    }

#ifdef KAIWA_HAS_PADDLEOCR
    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
    // A word card is open and the readings stay behind it: the card has the
    // main window, so nothing below may hide, show or take it.
    const bool behindCard = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup;

    if (!g_strip.enabled)
    {
        // The popup presentation, unchanged: the overlay stays hidden and
        // the Win32 popups are the only UI.
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
        if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
        {
            glfwSetWindowOpacity(overlayWindow, 0.0f);
        }
    }

    const double now = glfwGetTime();
    if (takeWatchLookNow())
    {
        g_watch.lastCaptureTime = 0.0; // unlocked (spec 032 T020): look at once
    }
    if (!watchPausedForLock() &&
        now - g_watch.lastCaptureTime >= KaiwaUI::Watch::lookDelay(g_watch.intervalSec, g_stability.pending()) &&
        g_watch.w >= 1.0 && g_watch.h >= 1.0)
    {
        g_watch.lastCaptureTime = now;

        // Dismiss and recall, mid-watch (FR-003). Toggling strip.enabled in
        // settings takes effect on the next tick; leaving Watch to change
        // how Watch looks would be a poor way to compare the two.
        const auto &settings = Settings::SettingsManager::get();
        const std::string readingMode = settings.getString("strip.reading_mode", "kana");
        const std::string readingCoverage = settings.getString("strip.reading_coverage", "kanji");
        if (readingMode != g_strip.readingMode || readingCoverage != g_strip.readingCoverage)
        {
            g_strip.readingMode = readingMode;
            g_strip.readingCoverage = readingCoverage;
            LOG_INFO("Watch readings changed to {}, coverage {}\n", readingMode, readingCoverage);
            // Refresh the current subtitle even when the video is paused.
            ++g_strip.wordsAsked;
            g_strip.recolour = true;
        }
        g_strip.onSubtitles = settings.getBool("strip.on_subtitles", false);
        const bool wanted = settings.getBool("strip.enabled", true);
        if (wanted != g_strip.enabled)
        {
            // Popup results need annotations that strip requests omit.
            ocrMgr.cancel();
            ++g_watch.session;
            g_strip.enabled = wanted;
            LOG_INFO("Watch presentation switched to {}\n", wanted ? "the reading strip" : "popups");
            if (!wanted)
            {
                // Hand the overlay back before the popups need the screen.
                releaseWatchStrip();
            }
            else
            {
                // The popups were the presentation a moment ago; they must
                // not stay on screen underneath the strip.
                destroyOcrPopups();
                g_strip.lastText.clear();
                g_stability.reset();
            }
        }

        // The look itself is off this thread (readWatchRegion); its answer
        // comes back in a later frame. The previous one still out - a
        // portal waiting on its dialog, a busy machine - drops this tick.
        if (!g_watch.reading)
        {
            if (g_sourceReadings.visible() &&
                !KaiwaUI::Strip::sourceReadingsExcludedFromCapture(g_sourceReadings.window()))
            {
                g_sourceReadings.hide();
            }
            readWatchRegion();
        }
    }

    if (!g_strip.enabled)
    {
        // Refresh popups when a result lands; never take focus from the video.
        presentOcrResult(/*takeFocus=*/false);
        return;
    }

    /* ── The strip ───────────────────────────────────────────────────── */

    // A result lands: the line's words are asked for ONCE, here, on the
    // result path. Back from a card: the same line, coloured afresh. Its
    // video frame has not changed, so no result is coming to do it.
    std::optional<std::string> rebuild;
    // A text not on the strip before, rather than the same one coloured
    // again: it needs a translation, and has no colours to keep meanwhile.
    bool fresh = false;
    if (g_strip.recolour && KaiwaUI::Strip::hasLine())
    {
        rebuild = g_strip.lastText;
    }
    g_strip.recolour = false;
    if (ocrMgr.hasResult())
    {
        auto capture = ocrMgr.popResult();
        auto &result = capture.result;
        const auto captureRegion = capture.region;
        auto observed = joinRecognised(result, captureRegion.x, captureRegion.y);
        if (isHearOverlayResult(observed))
        {
            LOG_DEBUG("Watch OCR: ignored Hear overlay text '{}'\n", observed.text);
            observed = {};
        }
        const bool croppedResult = captureRegion.h + 1.0 < g_watch.h;
        if (croppedResult && observed.text.empty())
        {
            // A subtitle can jump to a new row or disappear while the old
            // band is remembered. One full-frame retry prevents that stale
            // geometry from suppressing a real subtitle indefinitely.
            g_watch.forceFullCapture.store(true, std::memory_order_release);
            g_watch.blankResultCount.fetch_add(1, std::memory_order_relaxed);
            LOG_DEBUG("Watch OCR: cropped band was blank; scheduling full-frame retry\n");
        }
        const auto &settings = Settings::SettingsManager::get();
        KaiwaUI::Watch::StabilityPolicy policy;
        const bool stabilize = settings.getBool("strip.stabilize_text", true);
        policy.confirmations = stabilize ? 2 : 1;
        policy.holdSeconds =
            stabilize
                ? static_cast<double>(std::clamp(settings.getFloat("strip.text_hold_ms", 300), 0.0f, 1200.0f)) / 1000.0
                : 0;
        policy.blankSeconds =
            stabilize
                ? static_cast<double>(std::clamp(settings.getFloat("strip.blank_hold_ms", 600), 0.0f, 1500.0f)) / 1000.0
                : 0;
        policy.smoothing = std::clamp(settings.getFloat("strip.position_smoothing", 75), 0.0f, 95.0f) / 100.0f;
        // OCR boxes on moving video subtitles commonly jitter by a few
        // pixels even when the text is unchanged. Keep that jitter inside the
        // accepted geometry deadband; larger moves still pass through the
        // configured exponential smoothing above.
        policy.deadband = std::max(4.0f, g_strip.glyphSize * 0.08f);
        policy.showFirstAtOnce = stabilize;
        const auto rawText = observed.text;
        const bool changed = g_stability.observe(std::move(observed), now, policy);
        const Recognised &recognised = g_stability.current();
        LOG_DEBUG("Watch observation: raw='{}', accepted='{}', changed={}, pending={}, missing={}, OCR={} ms\n",
                  rawText, recognised.text, changed, g_stability.pending(), g_stability.missing(), result.elapsed_ms);
        g_strip.sourceLines = recognised.sourceLines;
        if (recognised.glyphSize > 0.0f)
        {
            g_strip.glyphSize = recognised.glyphSize;
        }
        if (recognised.text != g_strip.lastText)
        {
            rebuild = recognised.text;
            fresh = true;
        }
    }
    if (rebuild)
    {
        const std::string &text = *rebuild;
        g_strip.lastText = text;
        if (text.empty())
        {
            // A blank observation has been accepted by Stability after the
            // configured blank hold. Remove the line itself, not only its
            // overlay window; otherwise the next frame can redraw the old
            // helpers while the source subtitle is already gone.
            g_strip.sourceLines.clear();
            g_strip.pendingLog = false;
            KaiwaUI::Translation::takeResult();
            KaiwaUI::Strip::clearLine();
            g_sourceReadings.hide();
            if (!behindCard)
            {
                Kaiwa::Platform::Overlay::hide(overlayWindow);
            }
            return;
        }
        // The thresholds as Settings has them now: a change there is
        // used from the next line (FR-004), not the next Watch.
        const auto &settings = Settings::SettingsManager::get();
        g_strip.rule.learningDays = settings.getInt("strip.familiarity.learning_days", 2);
        g_strip.rule.knownDays = settings.getInt("strip.familiarity.known_days", 5);
        if (fresh)
        {
            // On the strip at once, as it was read; its words follow from
            // the Local lane (requestWords). Its translation is looked for
            // off this thread too (the corpus scan alone is about 25 ms);
            // until it comes back the row says it is looking, not that
            // there is none.
            KaiwaUI::Strip::Line plain;
            plain.text = text;
            plain.wordsPending = true;
            plain.translation.pending = true;
            plain.glyphSize = g_strip.glyphSize; // the words at the size they were read at (spec 036)
            KaiwaUI::Strip::setLine(std::move(plain));
            KaiwaUI::Translation::request(text);
        }
        // Back from a card, the line keeps its colours until the new ones
        // come; the log line is written when they do.
        requestWords(text);
    }

    // The translation, when it comes back for the line still showing. One
    // for a line since replaced is dropped: it belongs to other words.
    if (auto found = KaiwaUI::Translation::takeResult();
        found && KaiwaUI::Strip::hasLine() && found->recognised == g_strip.lastText)
    {
        LOG_INFO("Strip: translation {}\n", KaiwaUI::describeTranslation(found->line));
        KaiwaUI::Strip::setTranslation(std::move(found->line));
    }

    if (!KaiwaUI::Strip::hasLine())
    {
        // Nothing read yet. Stay out of the way rather than showing an
        // empty box over the video.
        if (!behindCard && glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
        {
            glfwSetWindowOpacity(overlayWindow, 0.0f);
        }
        return;
    }

    // Escape hides what is shown and Watch goes on; the next subtitle shows again.
    if (g_watchEscape.exchange(false, std::memory_order_relaxed))
    {
        g_strip.dismissed = true;
        g_strip.dismissedText = g_stability.current().text;
    }
    else if (g_strip.dismissed && g_stability.current().text != g_strip.dismissedText)
    {
        g_strip.dismissed = false;
    }
    const double lifetime =
        static_cast<double>(Settings::SettingsManager::get().getFloat("strip.stale_ms", 2000)) / 1000.0;
    if (g_strip.dismissed || g_stability.missing() || g_stability.stale(now, lifetime))
    {
        g_sourceReadings.hide();
        if (!behindCard)
        {
            Kaiwa::Platform::Overlay::hide(overlayWindow);
        }
        return;
    }
    if (!behindCard)
    {
        seizeHost();
    }

    const KaiwaUI::Strip::Rect region{static_cast<float>(g_watch.x), static_cast<float>(g_watch.y),
                                      static_cast<float>(g_watch.w), static_cast<float>(g_watch.h)};
    const KaiwaUI::Strip::Rect screen = screenAround(region);

    if (g_strip.onSubtitles)
    {
        if (!behindCard)
        {
            Kaiwa::Platform::Overlay::hide(overlayWindow);
        }
        if ((g_watch.reading || g_screenshot.busy) && g_sourceReadings.window() != nullptr &&
            !KaiwaUI::Strip::sourceReadingsExcludedFromCapture(g_sourceReadings.window()))
        {
            g_sourceReadings.hide();
            return;
        }
        const auto &line = KaiwaUI::Strip::currentLine();
        const auto appearance = KaiwaUI::Strip::sourceReadingAppearance();
        float margin = appearance.hover ? 240.0f : 24.0f;
        for (const auto &source : g_strip.sourceLines)
        {
            const float extent = source.vertical ? source.box.w : source.box.h;
            margin = std::max(margin,
                              extent * 3.0f * std::max(appearance.sizePercent, appearance.meaningSizePercent) / 100.0f +
                                  std::max({std::abs(appearance.offsetX), std::abs(appearance.offsetY),
                                            std::abs(appearance.meaningOffsetX), std::abs(appearance.meaningOffsetY)}) +
                                  8.0f);
        }
        const float left = std::max(screen.x, region.x - margin);
        const float top = std::max(screen.y, region.y - margin);
        const float right = std::min(screen.x + screen.w, region.x + region.w + margin);
        const float bottom = std::min(screen.y + screen.h, region.y + region.h + margin);
        const KaiwaUI::Strip::Rect bounds{left, top, right - left, bottom - top};
        KaiwaUI::Strip::SourceInteraction interaction;
        const auto count = KaiwaUI::Strip::presentSourceReadings(
            g_sourceReadings, line, g_strip.sourceLines, bounds, appearance,
            g_screenshot.requested ? &g_screenshot.overlay : nullptr, &interaction);
        raiseStripOnTop(g_sourceReadings.window(), now);
        if (interaction.openCard && interaction.token >= 0 && interaction.token < static_cast<int>(line.tokens.size()))
        {
            const auto token = line.tokens[static_cast<std::size_t>(interaction.token)];
            g_sourceReadings.hide();
            openCardFor(token, interaction.token);
        }
        if (g_strip.pendingLog)
        {
            LOG_INFO("Watch subtitle readings: {} runs, mode {}\n", count, g_strip.readingMode);
            g_strip.pendingLog = false;
        }
        return;
    }

    g_sourceReadings.hide();
    // Measure, place, then size the host to the answer. placeStrip owns
    // every rule about where it may go; nothing here re-decides one.
    KaiwaUI::Strip::Rect desired = KaiwaUI::Strip::desiredSize(screen.w * 0.9f);
    desired.w = std::max(desired.w, 320.0f);
    const KaiwaUI::Strip::Placement placement = KaiwaUI::Strip::placeStrip(region, screen, desired);

    const bool stripHadFocus = Kaiwa::Platform::Overlay::isForeground(overlayWindow);

    KaiwaUI::Strip::presentHost(overlayWindow, placement.rect);
    raiseStripOnTop(overlayWindow, now);

    if (g_strip.pendingLog)
    {
        // FR-012 / SC-003: once per built line, never per frame. Logged
        // here rather than at build time because the placement is half of
        // what the log records.
        LOG_INFO("{}\n", KaiwaUI::Strip::renderLogLine(KaiwaUI::Strip::currentLine(), placement));
        g_strip.pendingLog = false;
    }

    const KaiwaPalette &palette = kaiwaTheme();
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette.ground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoScrollbar;
    KaiwaUI::Strip::Hover hover;
    if (ImGui::Begin("##KaiwaReadingStrip", nullptr, flags))
    {
        hover = KaiwaUI::Strip::draw();
    }
    ImGui::End();

    // What pointing explains, shown under the strip next frame: the
    // legend - the three states, their colours and the thresholds - for
    // its swatches (FR-004); for the translation, its source and time, or
    // how to get one (FR-008).
    KaiwaUI::Strip::setNote(hover.legend        ? KaiwaUI::familiarityLegend(g_strip.rule)
                            : hover.translation ? KaiwaUI::translationNote(KaiwaUI::Strip::currentLine().translation)
                                                : std::string());

    // A card for the word the pointer rests on.
    if (hover.token != g_strip.hoverToken)
    {
        g_strip.hoverToken = hover.token;
        g_strip.hoverSince = now;
        g_strip.cardOpened = false;
    }
    const auto &tokens = KaiwaUI::Strip::currentLine().tokens;
    if (hover.token >= 0 && hover.token < static_cast<int32_t>(tokens.size()) && !g_strip.cardOpened &&
        now - g_strip.hoverSince >= kCardDwellSec)
    {
        g_strip.cardOpened = true;
        openCardFor(tokens[static_cast<std::size_t>(hover.token)], hover.token);
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // The assertion FR-002 needs, in the only place it can be made: if the
    // strip moved and the foreground window changed with it, the video just
    // lost focus and WS_EX_NOACTIVATE is not doing its job.
    if (!stripHadFocus && Kaiwa::Platform::Overlay::isForeground(overlayWindow))
    {
        LOG_WARN("Watch strip took focus from the video — WS_EX_NOACTIVATE is not holding\n");
    }
#else
    // Watch mode needs the native OCR engine.
    LOG_WARN("Watch mode unavailable: built without PaddleOCR\n");
    kaiwaWatchOn.store(false, std::memory_order_relaxed); // or holdWatch() would bring it straight back
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
#endif
}

namespace KaiwaUI::Watch
{
std::optional<BandReading> bandReading()
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    if (!kaiwaWatchOn.load(std::memory_order_relaxed) || g_watch.w <= 0.0 || g_watch.h <= 0.0)
    {
        return std::nullopt;
    }
    BandReading out;
    out.band = {static_cast<int32_t>(std::lround(g_watch.x)), static_cast<int32_t>(std::lround(g_watch.y)),
                static_cast<int32_t>(std::lround(g_watch.w)), static_cast<int32_t>(std::lround(g_watch.h))};
    // Each line's text is its range of the joined subtitle, in code points.
    std::vector<std::size_t> starts; // byte offset of each code point of lastText
    const std::string &text = g_strip.lastText;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
        {
            starts.push_back(i);
        }
    }
    starts.push_back(text.size());
    for (const KaiwaUI::Strip::SourceLine &source : g_strip.sourceLines)
    {
        if (source.beginCp >= source.endCp || source.endCp >= starts.size())
        {
            continue; // a range of an older text: the next frame brings the new one
        }
        BandLine line;
        line.box = {static_cast<int32_t>(std::lround(source.box.x)), static_cast<int32_t>(std::lround(source.box.y)),
                    static_cast<int32_t>(std::lround(source.box.w)), static_cast<int32_t>(std::lround(source.box.h))};
        line.text = text.substr(starts[source.beginCp], starts[source.endCp] - starts[source.beginCp]);
        line.vertical = source.vertical;
        out.lines.push_back(std::move(line));
    }
    return out;
#else
    return std::nullopt; // no Watch without the recogniser
#endif
}
} // namespace KaiwaUI::Watch