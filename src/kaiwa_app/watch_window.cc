/**
 * @file watch_window.cc
 * @brief Watch zone (issue #273): continuously re-capture a selected screen
 *        region and re-OCR it when its content changes, then show the result
 *        as the reading strip (spec 022, US1).
 *
 * Flow: Ctrl+Alt+W → KaiwaMode::WatchSelect (rubber-band selection, same UI as
 * one-shot OCR) → mouse-up stores the region via setWatchRegion() and enters
 * KaiwaMode::Watch. drawKaiwa_watchWindow() then runs once per rendered frame:
 * on a throttled interval it captures the region, compares it against the
 * previous capture, and submits it to the OCR worker only when the pixels
 * actually changed — an unchanged subtitle costs one small BitBlt and one
 * absdiff, no inference. Results are presented without taking focus so the
 * video keeps playing undisturbed. Ctrl+Alt+W again exits.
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
// LOG_WARN/LOG_ERROR are defined here, not by the project logger. This must be
// unconditional: the no-PaddleOCR branch below logs a warning, and pulling the
// macro in only under KAIWA_HAS_PADDLEOCR meant that branch never compiled.
#include "ocr/ocr_log.hh"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "kaiwa/platform/overlay.hh"

#ifdef KAIWA_HAS_PADDLEOCR
#include "kaiwa_snippet.hh"
#include "kaiwa_theme.hh"
#include "reading_strip.hh"
#include "reading_strip_window.hh"
#include "familiarity.hh"

#include "imgui.h"
#include "lookup_log.hh"
#include "nihongo/segmenter.hh"

#include "ocr/image_utils.hh"
#include "ocr/ocr_manager.hh"
#include <opencv2/core.hpp>

#include "popup_text.hh"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>
#endif

namespace
{
struct WatchState
{
    double x = 0, y = 0, w = 0, h = 0;
    double intervalSec = 0.4;
    double diffThreshold = 2.0;
    double lastCaptureTime = 0.0;
#ifdef KAIWA_HAS_PADDLEOCR
    cv::Mat prevFrame;
#endif
};

WatchState g_watch;

#ifdef KAIWA_HAS_PADDLEOCR
/// Mean absolute per-pixel difference against the previous capture.
/// Cheap on a subtitle-strip-sized region; the threshold absorbs
/// compression/dithering noise so a static frame never reaches OCR.
bool frameChanged(const cv::Mat &frame)
{
    if (g_watch.prevFrame.empty() || frame.size() != g_watch.prevFrame.size() ||
        frame.type() != g_watch.prevFrame.type())
    {
        return true;
    }

    // Spec 019: absdiff followed by mean, written out. One pass instead
    // of two and no temporary the size of the frame, which on a subtitle
    // strip re-read every 400 ms is the difference between allocating
    // nothing and allocating constantly.
    const int channels = frame.channels();
    double total = 0.0;
    std::size_t count = 0;
    for (int y = 0; y < frame.rows; ++y)
    {
        const uint8_t *a = frame.ptr<uint8_t>(y);
        const uint8_t *b = g_watch.prevFrame.ptr<uint8_t>(y);
        const int n = frame.cols * channels;
        for (int i = 0; i < n; ++i)
        {
            total += std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i]));
        }
        count += static_cast<std::size_t>(n);
    }
    const double score = count != 0 ? total / static_cast<double>(count) : 0.0;
    return score > g_watch.diffThreshold;
}

/* ── The strip ──────────────────────────────────────────────────────── */

/// The overlay's own size floor, from captureOverlayInit (NC-2).
constexpr int kOverlayMinW = 640;
constexpr int kOverlayMinH = 480;

struct StripState
{
    bool enabled = true;
    KaiwaUI::FamiliarityRule rule;
    /// True while the strip owns the overlay's geometry, so the restore on
    /// the way out happens exactly once and only if it is owed.
    bool ownsHost = false;
    /// The overlay's size floor, saved before the strip lowers it. The
    /// overlay is normally a monitor-sized surface with a 640x480 minimum
    /// (NC-2); a subtitle strip is a fraction of that in both directions,
    /// and without this the window simply refuses to be the size the
    /// placement asked for.
    int savedMinW = 640;
    int savedMinH = 480;
    /// The text last turned into a line. Watch re-OCRs whenever pixel noise
    /// trips the change gate, and rebuilding an identical line would throw
    /// away the measurement and flicker for nothing.
    std::string lastText;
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
    int hoverToken = -1;
    double hoverSince = 0.0;
    bool cardOpened = false;
    /// A card was opened from the strip: on the way back, the line is
    /// coloured again, since the card was a lookup and may have saved
    /// the word.
    bool recolour = false;
};

/// How long the pointer rests on a word before its card opens. [H]
constexpr double kCardDwellSec = 0.35;

StripState g_strip;

/// Distinct days this word was looked up. One log, opened once.
int distinctDaysOf(const std::string &surface)
{
    static Notes::LookupLog log;
    try
    {
        return log.stats(surface).distinctDays;
    }
    catch (const std::exception &e)
    {
        LOG_DEBUG("Strip: lookup stats for '{}' failed: {}\n", surface, e.what());
        return 0;
    }
}

/// The OCR result's items as one line, in the order the engine returned
/// them, low-confidence boxes and boxes without Japanese dropped exactly
/// as the popup path drops them.
/// What the strip reads from one OCR result: the line's text, and how big
/// its glyphs are (spec 036).
struct Recognised
{
    std::string text;
    float glyphSize = 0.0f; ///< The median of the kept lines' glyph sizes; 0 when none was measured.
};

Recognised joinRecognised(const Kaiwa::OCR::OCREngineResult &result)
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
    Recognised out;
    std::vector<float> sizes;
    for (const std::size_t index : PopupText::readingOrder(boxes))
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
        out.text += item.text;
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
/// (#328). Held across the tokenize and the per-token queries, then dropped
/// before anything is drawn.
std::vector<KaiwaUI::Strip::Token> tokenizeForStrip(const std::string &text)
{
    std::vector<KaiwaUI::Strip::Token> out;
    auto search = SnippetProcessor::get().lockSearch();
    if (!search || !search->jmdict)
    {
        return out;
    }

    // The words the overlay shows for the same line (Segmenter::words).
    // Until 2026-10-01 the strip ran the tokenizer with no options at all,
    // neither the overlay's words nor the engine's shipping profile.
    for (const Tokenizer::Token &token : Segmenter::words(text, *search))
    {
        if (token.text.empty())
        {
            continue;
        }
        KaiwaUI::Strip::Token st;
        st.surface = token.text;
        st.beginCp = token.start;
        st.endCp = token.end;
        if (token.dict_id.has_value())
        {
            st.entryId = *token.dict_id;
            const auto readings = search->jmdict->reading_by_id(st.entryId);
            if (!readings.empty())
            {
                st.reading = readings.front();
            }
            const auto kanji = search->jmdict->kanji_by_id(st.entryId);
            st.dictionaryForm = kanji.empty() ? st.reading : kanji.front();
            // A word already written in kana needs no reading above it.
            if (st.reading == st.surface)
            {
                st.reading.clear();
            }
        }
        out.push_back(std::move(st));
    }
    return out;
}

/// The monitor the watched region sits on, as a rectangle in the same
/// virtual-desktop coordinates the region uses.
KaiwaUI::Strip::Rect screenAround(const KaiwaUI::Strip::Rect &region)
{
    int count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    const float cx = region.x + region.w * 0.5f;
    const float cy = region.y + region.h * 0.5f;
    for (int i = 0; i < count; ++i)
    {
        const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
        int mx = 0, my = 0;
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
    int mx = 0, my = 0;
    glfwGetMonitorPos(primary, &mx, &my);
    return KaiwaUI::Strip::Rect{static_cast<float>(mx), static_cast<float>(my), static_cast<float>(mode->width),
                                static_cast<float>(mode->height)};
}

/// Take the overlay over for the strip: no activation, no frame, and a size
/// floor low enough for one line of text. Not click-through: the window is
/// exactly the strip, so it covers nothing of the video, and the words
/// must be pointable (research R1).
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
void openCardFor(const KaiwaUI::Strip::Token &token)
{
    RECORD_CALL();
    if (!SnippetProcessor::get().addSnippet(token.surface, KaiwaUI::Strip::currentLine().text))
    {
        return; // not a Japanese word: no card, and the strip stays
    }
    lendHostToCard();
    g_strip.recolour = true;
    kaiwaLookupReturnMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
    kaiwaCurrentMode.store(KaiwaMode::Lookup, std::memory_order_relaxed);
    LOG_DEBUG("Strip: card for '{}'\n", token.surface);
}

#endif
} // namespace

void setWatchRegion(double x, double y, double w, double h)
{
    RECORD_CALL();
    g_watch.x = x;
    g_watch.y = y;
    g_watch.w = w;
    g_watch.h = h;
    g_watch.lastCaptureTime = 0.0; // capture immediately on the first tick
#ifdef KAIWA_HAS_PADDLEOCR
    g_watch.prevFrame.release();
#endif

    // Read the tuning once per watch session — not per frame (settings reads
    // walk a locked YAML tree).
    const auto &settings = Settings::SettingsManager::get();
    g_watch.intervalSec = settings.getInt("ocr.watch.interval_ms", 400) / 1000.0;
    g_watch.diffThreshold = static_cast<double>(settings.getFloat("ocr.watch.diff_threshold", 2.0f));

#ifdef KAIWA_HAS_PADDLEOCR
    // Seeded here and re-read on every capture tick, so it can be changed
    // while Watch is running (FR-003).
    g_strip.enabled = settings.getBool("strip.enabled", true);
    g_strip.rule.learningDays = settings.getInt("strip.familiarity.learning_days", 2);
    g_strip.rule.knownDays = settings.getInt("strip.familiarity.known_days", 5);
    g_strip.lastText.clear();
    KaiwaUI::Strip::clearLine();
    LOG_INFO("Watch presentation: {}\n", g_strip.enabled ? "reading strip" : "popups (strip.enabled=false)");
#endif

    LOG_INFO("Watch zone armed: ({:.0f},{:.0f}) {:.0f}x{:.0f}, interval {:.0f}ms, threshold {:.1f}\n", x, y, w, h,
             g_watch.intervalSec * 1000.0, g_watch.diffThreshold);
}

void releaseWatchStrip()
{
#ifdef KAIWA_HAS_PADDLEOCR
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

void drawKaiwa_watchWindow()
{
    RECORD_CALL();

#ifdef KAIWA_HAS_PADDLEOCR
    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();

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
    if (!watchPausedForLock() && now - g_watch.lastCaptureTime >= g_watch.intervalSec && g_watch.w >= 1.0 &&
        g_watch.h >= 1.0)
    {
        g_watch.lastCaptureTime = now;

        // Dismiss and recall, mid-watch (FR-003). Toggling strip.enabled in
        // settings takes effect on the next tick; leaving Watch to change
        // how Watch looks would be a poor way to compare the two.
        const bool wanted = Settings::SettingsManager::get().getBool("strip.enabled", true);
        if (wanted != g_strip.enabled)
        {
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
            }
        }

        const Kaiwa::Platform::Image capture =
            Kaiwa::Platform::ScreenCapture::grab({static_cast<int>(g_watch.x), static_cast<int>(g_watch.y),
                                                  static_cast<int>(g_watch.w), static_cast<int>(g_watch.h)});
        // A refused or stopped share says so once, where Watch is, rather
        // than leave Watch looking at nothing (spec 032 T021).
        static bool toldRefused = false;
        if (capture.empty() && Kaiwa::Platform::ScreenCapture::state() == Kaiwa::Platform::ServiceState::Refused)
        {
            if (!toldRefused)
            {
                toldRefused = true;
                showCaptureFailed(g_watch.x, g_watch.y, /*refused=*/true, Kaiwa::Platform::ScreenCapture::lastError());
            }
        }
        else if (!capture.empty())
        {
            toldRefused = false;
        }
        {
            cv::Mat frame = Kaiwa::OCR::imageToMat(capture);
            if (!frame.empty() && frameChanged(frame))
            {
                g_watch.prevFrame = frame.clone();
                // Watch mode refreshes continuously; a per-frame toast would be noise.
                hideCaptureStatus();
                // Latest-wins single-slot queue: a burst of changes never backs up.
                ocrMgr.submitCapture(std::move(frame), g_watch.x, g_watch.y, g_watch.w, g_watch.h);
            }
        }
    }

    if (!g_strip.enabled)
    {
        // Refresh popups when a result lands; never take focus from the video.
        presentOcrResult(/*takeFocus=*/false);
        return;
    }

    /* ── The strip ───────────────────────────────────────────────────── */

    // A result lands: build the line ONCE, here, on the result path.
    // Back from a card: the same line, coloured afresh. Its video frame
    // has not changed, so no result is coming to do it.
    std::optional<std::string> rebuild;
    // The translation a rebuild of the SAME line keeps: it was looked up
    // for this text already.
    std::optional<KaiwaUI::TranslationLine> kept;
    if (g_strip.recolour && KaiwaUI::Strip::hasLine())
    {
        rebuild = g_strip.lastText;
        kept = KaiwaUI::Strip::currentLine().translation;
    }
    g_strip.recolour = false;
    if (ocrMgr.hasResult())
    {
        auto result = ocrMgr.popResult();
        const Recognised recognised = joinRecognised(result);
        if (recognised.glyphSize > 0.0f)
        {
            g_strip.glyphSize = recognised.glyphSize;
        }
        if (recognised.text != g_strip.lastText)
        {
            rebuild = recognised.text;
            kept.reset();
        }
    }
    if (rebuild)
    {
        const std::string &text = *rebuild;
        g_strip.lastText = text;
        // A new line's translation is looked for off this thread (the
        // corpus scan alone is about 25 ms); until it comes back the row
        // says it is looking, not that there is none.
        KaiwaUI::TranslationLine translation;
        if (kept)
        {
            translation = *kept;
        }
        else
        {
            translation.pending = true;
            KaiwaUI::Translation::request(text);
        }
        // The thresholds as Settings has them now: a change there is
        // used from the next line (FR-004), not the next Watch.
        const auto &settings = Settings::SettingsManager::get();
        g_strip.rule.learningDays = settings.getInt("strip.familiarity.learning_days", 2);
        g_strip.rule.knownDays = settings.getInt("strip.familiarity.known_days", 5);
        KaiwaUI::Strip::Line line =
            KaiwaUI::Strip::buildLine(text, tokenizeForStrip(text), g_strip.rule, distinctDaysOf,
                                      // Saved to the flashcards: Anki has it, by the local
                                      // record - never a request to Anki per line.
                                      KaiwaUI::Flashcards::isSaved, translation);
        line.glyphSize = g_strip.glyphSize; // the words at the size they were read at (spec 036)
        KaiwaUI::Strip::setLine(std::move(line));
        g_strip.pendingLog = true;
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
        if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
        {
            glfwSetWindowOpacity(overlayWindow, 0.0f);
        }
        return;
    }

    seizeHost();

    const KaiwaUI::Strip::Rect region{static_cast<float>(g_watch.x), static_cast<float>(g_watch.y),
                                      static_cast<float>(g_watch.w), static_cast<float>(g_watch.h)};
    const KaiwaUI::Strip::Rect screen = screenAround(region);

    // Measure, place, then size the host to the answer. placeStrip owns
    // every rule about where it may go; nothing here re-decides one.
    KaiwaUI::Strip::Rect desired = KaiwaUI::Strip::desiredSize(screen.w * 0.9f);
    desired.w = std::max(desired.w, 320.0f);
    const KaiwaUI::Strip::Placement placement = KaiwaUI::Strip::placeStrip(region, screen, desired);

    const bool stripHadFocus = Kaiwa::Platform::Overlay::isForeground(overlayWindow);

    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    glfwSetWindowPos(overlayWindow, static_cast<int>(placement.rect.x), static_cast<int>(placement.rect.y));
    glfwSetWindowSize(overlayWindow, std::max(1, static_cast<int>(placement.rect.w)),
                      std::max(1, static_cast<int>(placement.rect.h)));
    glfwSetWindowOpacity(overlayWindow, 0.96f);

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
    if (hover.token >= 0 && hover.token < static_cast<int>(tokens.size()) && !g_strip.cardOpened &&
        now - g_strip.hoverSince >= kCardDwellSec)
    {
        g_strip.cardOpened = true;
        openCardFor(tokens[static_cast<std::size_t>(hover.token)]);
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
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
#endif
}
