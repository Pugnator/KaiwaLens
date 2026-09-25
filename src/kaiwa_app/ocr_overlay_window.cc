#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_ocr.hpp"
#include "ocr/ocr_engine.hpp"
#include "kaiwa_snippet.hpp"
#include "ui_text.hpp"
#include "nihongo/tokenizer.hpp"
#include "nihongo/tokenizer_factory.hpp"
#include "nihongo/tokenizer_dicts.hpp"
#include "nihongo/grammar/constructions.hpp"
#include "nihongo/grammar/stemmer_base.hpp"
#include "nihongo/grammar/unidic_lemmatizer_source.hpp"
#include "popup_text.hpp"
#include "popup_interaction.hpp"
#include "focus_tour.hpp"
#include "tour_anchors.hpp"
#include "tour_script.hpp"
#include "logger/log.hpp"

#include <algorithm>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <commctrl.h>
#include <richedit.h>

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#endif

#include "settings/manager.hpp"

#include "metrics/profiler.hpp"

// ── UTF-8 helpers for vertical text ─────────────────────────────────
// Pure text geometry lives in popup_text.{hpp,cc} so it can be unit-tested
// without a window (tests/cpp/ui/tst_popup_text.cc); these thin aliases keep
// the call sites below unchanged.
static int utf8CharCount(const char *s)
{
    return PopupText::utf8CharCount(s);
}

static std::wstring utf8ToWide(const std::string &s)
{
    return PopupText::utf8ToWide(s);
}

static std::string wideToUtf8(const std::wstring &ws)
{
    return PopupText::wideToUtf8(ws);
}

static std::pair<int, int> findSpanInDisplayText(const std::wstring &wtext, const std::wstring &surface)
{
    return PopupText::findSpan(wtext, surface);
}

// Overlay opacity defaults – overridable via settings
static constexpr float kDefaultSelectionOpacity = 0.3f;
static constexpr float kDefaultResultOpacity = 1.0f;

static float getSelectionOpacity()
{
    // Key must match basic_settings.yml (ocr.overlay.*) — the old flat keys
    // never existed there, so the shipped values were dead (#284).
    return Settings::SettingsManager::get().getFloat("ocr.overlay.opacity_selection", kDefaultSelectionOpacity);
}
static float getResultOpacity()
{
    return Settings::SettingsManager::get().getFloat("ocr.overlay.opacity_results", kDefaultResultOpacity);
}

// ── RichEdit DLL — loaded once at first use ─────────────────────────────────────
// We want RICHEDIT50W (Msftedit). Fall back to RichEdit20W (Riched20) if absent.
static const wchar_t *loadRichEditClass()
{
    RECORD_CALL();
    if (LoadLibraryW(L"Msftedit.dll"))
    {
        return L"RichEdit50W";
    }
    if (LoadLibraryW(L"Riched20.dll"))
    {
        return L"RichEdit20W";
    }
    return L"EDIT"; // last resort — no colors
}
static const wchar_t *const kRichEditClass = loadRichEditClass();

// Token color palette (dark-theme foreground colors, cycled by token index).
static const COLORREF kTokenColors[] = {
    RGB(135, 206, 250), // sky blue
    RGB(144, 238, 144), // light green
    RGB(255, 178, 80),  // orange
    RGB(238, 130, 238), // violet
    RGB(255, 255, 100), // yellow
};
constexpr int kNumTokenColors = static_cast<int>(std::size(kTokenColors));

/// Locate @p surface (wide) inside display text @p wtext, tolerating the
/// separators the display inserts (spaces between tokens, newlines in
/// vertical popups). @return {begin, end} in wtext, or {-1, -1}.
/// Apply alternating foreground colors to each space-delimited token in @p wtext.
/// Colour each token. The ranges come from the display builder rather than
/// from scanning for spaces: the spaces are gone, because drawing them pushed
/// the overlay off the text it sits on (field report, 2026-09-06).
static void applyTokenColors(HWND hRichEdit, const std::vector<std::pair<int, int>> &tokens)
{
    RECORD_CALL();
    int colorIdx = 0;
    for (const auto &[wordStart, wordEnd] : tokens)
    {
        if (wordEnd <= wordStart)
        {
            continue;
        }
        SendMessageW(hRichEdit, EM_SETSEL, wordStart, wordEnd);

        CHARFORMAT2W cf{};
        cf.cbSize = sizeof(CHARFORMAT2W);
        cf.dwMask = CFM_COLOR | CFM_EFFECTS;
        cf.dwEffects = 0; // clear CFE_AUTOCOLOR
        cf.crTextColor = kTokenColors[colorIdx % kNumTokenColors];
        SendMessageW(hRichEdit, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf));
        ++colorIdx;
    }
    // Deselect.
    SendMessageW(hRichEdit, EM_SETSEL, -1, 0);
}

/**
 * @brief Tokenize @p text and join tokens with spaces for display in OCR popups.
 *
 * Called from the OCR worker thread (see OCRManager::setResultPostProcessor):
 * max-matching issues dictionary queries per candidate substring, which is far
 * more work than can be done between two frames.
 *
 * Uses the SnippetProcessor's already-initialised DictSearch so we don't open
 * an extra DB connection. Falls back to the raw text when the search is not
 * yet ready.
 */
/// Learner-facing display segmentation (#286 feedback): greedy scan over the
/// raw line — at each position the longest span that is a dictionary word or
/// deinflects to one becomes ONE display token. 認めました stays whole
/// (Yomitan-style) instead of the morpheme split 認め|ま|し|た, and
/// lexicalized expressions like ならない win over their decomposition.
/// Falls back to empty (caller keeps the tokenizer output) when the
/// dictionary is not ready. UI-thread only (Lua-backed).
static std::string scanMergedDisplay(const std::string &raw)
{
    RECORD_CALL();
    if (raw.empty())
    {
        return {};
    }

    auto cpLen = [](unsigned char lead) -> size_t
    {
        if (lead < 0x80)
        {
            return 1;
        }
        if (lead < 0xE0)
        {
            return 2;
        }
        if (lead < 0xF0)
        {
            return 3;
        }
        return 4;
    };

    std::string out;
    std::string pending; // run of non-scannable chars (latin, digits, punct)
    bool sawJapanese = false;
    size_t pos = 0;

    auto flushPending = [&]()
    {
        if (pending.empty())
        {
            return;
        }
        if (!out.empty())
        {
            out += ' ';
        }
        out += pending;
        pending.clear();
    };

    while (pos < raw.size())
    {
        const std::string scanned = Grammar::scanLookupPrefix(raw.substr(pos));
        if (!scanned.empty())
        {
            sawJapanese = true;
            flushPending();
            if (!out.empty())
            {
                out += ' ';
            }
            out += scanned;
            pos += scanned.size();
        }
        else
        {
            const size_t len = cpLen(static_cast<unsigned char>(raw[pos]));
            pending += raw.substr(pos, len);
            pos += len;
        }
    }
    flushPending();

    // Nothing resolved at all — dictionary probably unavailable; let the
    // caller use the tokenizer output instead.
    return sawJapanese ? out : std::string();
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

    // Whether UniDic holds data cannot change while the app runs, and answering
    // it opens a connection and counts a whole table — resolve it once rather
    // than for every recognised line.
    static const bool unidicPopulated = !DictManagement::isUniDicEmpty();

    Tokenizer::JMDictTokenizerDict dict(search->jmdict.get());
    Tokenizer::Options opts;
    opts.morph_recheck = search->unidict && unidicPopulated;
    // Corpus-verified (tst_tokenizer_corpus.cc): frequency weighting adds
    // +1.5pt F1 on top of morph_recheck; bidirectional measurably hurts.
    opts.frequency_weighted = true;
    Grammar::UniDicLemmatizerSource morphSrc(search->unidict.get());
    // Engine chosen by the factory (#317): MeCab when its dictionary is
    // retained, this max-match profile as the fallback.
    const auto tk = Tokenizer::makeTokenizer(dict, opts, opts.morph_recheck ? &morphSrc : nullptr);

    const auto tokens = tk->tokenize(text);
    std::string out;
    out.reserve(text.size() + tokens.size());
    for (const auto &t : tokens)
    {
        if (!out.empty())
        {
            out += ' ';
        }
        out += t.text;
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
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwRestoreWindow(overlayWindow);
    }

    GLFWmonitor *monitor = getMonitorAtCursor();
    const GLFWvidmode *mode = glfwGetVideoMode(monitor);
    int monX = 0, monY = 0;
    glfwGetMonitorPos(monitor, &monX, &monY);

    glViewport(0, 0, mode->width, mode->height);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    glfwSetWindowPos(overlayWindow, monX, monY);
    glfwSetWindowSize(overlayWindow, mode->width - 1, mode->height - 1);
    glfwSetWindowOpacity(overlayWindow, getSelectionOpacity());

    if (selection_started)
    {
        auto *draw_list = ImGui::GetForegroundDrawList();
        draw_list->AddRect(ImVec2(initial_x, initial_y), ImVec2(current_x, current_y), IM_COL32(0, 255, 0, 255), 0.0f,
                           0, 2.0f);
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

// ── Native OCR result popup windows ─────────────────────────────────

struct OcrPopupUserData
{
    std::string text;   // raw OCR text — used for snippet lookup
    std::wstring wtext; // display text (tokenized, spaces between words)
    bool vertical;
    HFONT hFont;
    HWND hEdit; // child EDIT control for selectable text
    /// [begin, end) per token over `wtext`, since the display no longer
    /// carries space separators to recover them from.
    std::vector<std::pair<int, int>> tokenRanges;
    HBRUSH hBgBrush;             // dark background brush
    std::string lastHoveredWord; // debounce — only trigger when the word changes

    /// Grammar constructions found in the line (issue #271): character spans
    /// in wtext (display coordinates) and the raw matched surface. Spans are
    /// underlined; a click inside one looks up the whole pattern.
    struct ConstructionSpan
    {
        int begin = 0;
        int end = 0;
        std::string surface;
    };
    std::vector<ConstructionSpan> constructions;
};

/// Underline the recognized grammar-construction spans (issue #271).
static void applyConstructionUnderlines(HWND hRichEdit, const std::vector<OcrPopupUserData::ConstructionSpan> &spans)
{
    RECORD_CALL();
    for (const auto &span : spans)
    {
        SendMessageW(hRichEdit, EM_SETSEL, span.begin, span.end);
        CHARFORMAT2W cf{};
        cf.cbSize = sizeof(CHARFORMAT2W);
        cf.dwMask = CFM_UNDERLINE;
        cf.dwEffects = CFE_UNDERLINE;
        SendMessageW(hRichEdit, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf));
    }
    SendMessageW(hRichEdit, EM_SETSEL, -1, 0);
}

static std::vector<HWND> g_ocrPopups;

/**
 * @brief What a hover or click on these popups would look up, without
 *        asking the grammar scanner.
 *
 * A construction's surface, exactly as onClick sends it. And every token
 * as itself, which is what the scan resolves to for most of them: the
 * scan runs from the token to the end of the line and keeps the longest
 * dictionary word, and for a noun, a particle or a kanji compound that is
 * the token. A verb with auxiliaries scans wider - 食べなかった, not
 * 食べ - so its hover misses the pool and is built as it always was.
 *
 * The scan itself cannot be run here to close that gap: it goes through a
 * Lua state with no locking whose contract is the UI/grammar thread
 * (stemmer_base.hpp), and the prefetch runs on the snippet worker.
 * Resolving every token on the UI thread instead would put hundreds of
 * scans between the capture and its popups - slowing exactly what this
 * exists to speed up.
 *
 * In reading order, deduplicated, and capped: a dense page has thousands
 * of tokens and the user will point at a handful, so the first lines are
 * the best guess and the rest is wasted work. [H] 160 - one screenful of
 * subtitles or a paragraph; not measured.
 */
/// Where the recognised words are, for the focus tour (spec 023): every
/// visible popup, as one rectangle. Asked for when a step lights them.
static std::optional<Tour::Rect> popupsArea()
{
    RECORD_CALL();
    Tour::Rect area;
    for (HWND popup : g_ocrPopups)
    {
        RECT r{};
        if (IsWindowVisible(popup) && GetWindowRect(popup, &r))
        {
            area = Tour::unite(area, Tour::Rect{r.left, r.top, r.right, r.bottom});
        }
    }
    return area.empty() ? std::nullopt : std::optional<Tour::Rect>(area);
}

static std::vector<std::string> prefetchLookups()
{
    RECORD_CALL();
    constexpr std::size_t kMaxPrefetch = 160;
    std::vector<std::string> lookups;
    std::unordered_set<std::string> seen;
    const auto add = [&](std::string lookup)
    {
        if (!lookup.empty() && lookups.size() < kMaxPrefetch && seen.insert(lookup).second)
        {
            lookups.push_back(std::move(lookup));
        }
    };
    for (HWND popup : g_ocrPopups)
    {
        const auto *data = reinterpret_cast<const OcrPopupUserData *>(GetWindowLongPtrW(popup, GWLP_USERDATA));
        if (data == nullptr)
        {
            continue;
        }
        for (const auto &span : data->constructions)
        {
            add(span.surface);
        }
        for (const auto &[begin, end] : data->tokenRanges)
        {
            const std::wstring token = PopupText::stripSeparators(data->wtext, begin, end);
            if (PopupInteraction::isWord(token)) // punctuation is never looked up
            {
                add(PopupText::wideToUtf8(token));
            }
        }
    }
    return lookups;
}
static const wchar_t *OCR_POPUP_CLASSW = L"KaiwaOcrPopup";
static bool g_ocrPopupRegistered = false;
// Identical consecutive results must not rebuild the windows (no flicker).
static std::string g_lastResultSignature;

// ── Capture status toast (#278) ─────────────────────────────────────────
// A capture used to give no sign of life between mouse-up and popups, and
// failures (timeout, no text, engine down) were silent. This small
// non-activating window covers both.
static HWND g_statusWindow = nullptr;
static const wchar_t *STATUS_CLASSW = L"KaiwaCaptureStatus";
static bool g_statusClassRegistered = false;
static std::wstring g_statusText;
static bool g_statusIsError = false;
static double g_statusHideAt = 0.0; // glfwGetTime deadline; 0 = sticky
static double g_statusStartedAt = 0.0;
static bool g_awaitingResult = false; // a capture is in flight
static int g_statusX = 0;
static int g_statusY = 0;

static LRESULT CALLBACK StatusWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    RECORD_CALL();
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);
        HBRUSH bg = CreateSolidBrush(g_statusIsError ? RGB(120, 30, 30) : RGB(25, 25, 25));
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, g_statusIsError ? RGB(255, 200, 200) : RGB(230, 230, 230));
        DrawTextW(hdc, g_statusText.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hWnd, &ps);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static void showStatus(const std::wstring &text, bool isError, double holdSeconds)
{
    RECORD_CALL();
    g_statusText = text;
    g_statusIsError = isError;
    g_statusHideAt = holdSeconds > 0.0 ? glfwGetTime() + holdSeconds : 0.0;

    if (!g_statusClassRegistered)
    {
        WNDCLASSEXW wc = {sizeof(WNDCLASSEXW)};
        wc.lpfnWndProc = StatusWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = STATUS_CLASSW;
        RegisterClassExW(&wc);
        g_statusClassRegistered = true;
    }

    // At least 260 wide, and as wide as the text needs: the messages come
    // from the lookup now, and a translation is often longer than the
    // English this width was chosen for (spec 024, FR-009).
    int kW = 260;
    constexpr int kH = 34;
    if (!g_statusWindow)
    {
        g_statusWindow = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
                                         STATUS_CLASSW, L"", WS_POPUP, g_statusX, g_statusY, kW, kH, nullptr, nullptr,
                                         GetModuleHandleW(nullptr), nullptr);
        if (g_statusWindow)
        {
            SetLayeredWindowAttributes(g_statusWindow, 0, 225, LWA_ALPHA);
        }
    }
    if (g_statusWindow)
    {
        // Measured with the window's own DC, so with the font WM_PAINT draws in.
        if (HDC dc = GetDC(g_statusWindow))
        {
            RECT need{0, 0, 0, 0};
            DrawTextW(dc, g_statusText.c_str(), -1, &need, DT_CALCRECT | DT_SINGLELINE);
            ReleaseDC(g_statusWindow, dc);
            kW = (std::max)(kW, static_cast<int>(need.right - need.left) + 24);
        }
        SetWindowPos(g_statusWindow, HWND_TOPMOST, g_statusX, g_statusY, kW, kH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(g_statusWindow, nullptr, TRUE);
    }
}

void hideCaptureStatus()
{
    RECORD_CALL();
    g_awaitingResult = false;
    g_statusHideAt = 0.0;
    if (g_statusWindow)
    {
        ShowWindow(g_statusWindow, SW_HIDE);
    }
}

void noteCaptureSubmitted(double x, double y, bool engineReady)
{
    RECORD_CALL();
    g_statusX = static_cast<int>(x);
    g_statusY = static_cast<int>(y) - 40; // just above the captured region
    if (g_statusY < 0)
    {
        g_statusY = static_cast<int>(y) + 8;
    }

    if (!engineReady)
    {
        g_awaitingResult = false;
        showStatus(KaiwaUI::Text::wide(KaiwaUI::Text::tr("capture.status.models_failed")), true, 4.0);
        return;
    }
    g_awaitingResult = true;
    g_statusStartedAt = glfwGetTime();
    showStatus(KaiwaUI::Text::wide(KaiwaUI::Text::tr("capture.status.recognizing")), false, 0.0);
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
            showStatus(KaiwaUI::Text::wide(KaiwaUI::Text::tr("capture.status.timed_out")), true, 3.0);
        }
    }
#endif
}
#ifndef KAIWA_HAS_PADDLEOCR
static std::string g_lastLegacyResultId;
#endif

/// The glyph under a client-area point. EM_CHARFROMPOS gives the nearest
/// caret position, which for the right part of a glyph is the boundary
/// after it (PopupText::glyphIndexFromCaret).
static int charIndexAtPoint(HWND hEdit, int mx, int my)
{
    RECORD_CALL();
    POINTL pl = {mx, my};
    const int caret = static_cast<int>(SendMessageW(hEdit, EM_CHARFROMPOS, 0, reinterpret_cast<LPARAM>(&pl)));
    const LRESULT packed = SendMessageW(hEdit, EM_POSFROMCHAR, static_cast<WPARAM>(caret), 0);
    const int caretX = static_cast<int>(static_cast<short>(LOWORD(packed)));
    return PopupText::glyphIndexFromCaret(caret, mx, caretX);
}

/// Current display text of an edit control.
static std::wstring editText(HWND hEdit)
{
    RECORD_CALL();
    const int length = GetWindowTextLengthW(hEdit);
    if (length <= 0)
    {
        return {};
    }
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(hEdit, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

/// Queue @p word for analysis and switch the UI to the word-info view.
/// addSnippet is a non-blocking enqueue, so this is safe to call from a window
/// procedure — the snippet worker already owns the lookup. @p context is the
/// OCR line the word came from, recorded into the lookup history (#368).
static void requestWordInfo(const std::string &word, const std::string &context = {})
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
static bool executeDecision(OcrPopupUserData *data, const PopupInteraction::Decision &decision)
{
    RECORD_CALL();
    using PopupInteraction::Action;
    switch (decision.action)
    {
    case Action::LookupExact:
        data->lastHoveredWord = decision.payload;
        LOG_DEBUG("Popup lookup: {}\n", decision.payload);
        requestWordInfo(decision.payload, data->text);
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
        data->lastHoveredWord = decision.fallback; // debounce on the token
        LOG_DEBUG("Popup scan lookup: {}\n", resolved);
        requestWordInfo(resolved, data->text);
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

// ── The pinned word ──────────────────────────────────────────────────
//
// A click (or Space) pins the card to its word: until the card closes,
// pointing at another word does not replace it. Reading a card and
// moving the mouse towards its buttons used to swap it for whatever word
// lay on the way. The pinned word is marked in the text it came from.
static bool g_pinActive = false;
static PopupInteraction::WordPosition g_pinned; ///< the marked token
/// The word whose card is showing, however it was opened: where Space
/// steps on from.
static PopupInteraction::WordPosition g_shown;
static const COLORREF kPinnedBack = RGB(92, 74, 24);

static OcrPopupUserData *popupData(HWND popup)
{
    return reinterpret_cast<OcrPopupUserData *>(GetWindowLongPtrW(popup, GWLP_USERDATA));
}

/// The popup and token under character @p charIndex of @p edit.
static PopupInteraction::WordPosition positionOf(HWND edit, int charIndex)
{
    RECORD_CALL();
    for (int p = 0; p < static_cast<int>(g_ocrPopups.size()); ++p)
    {
        const auto *data = popupData(g_ocrPopups[p]);
        if (data == nullptr || data->hEdit != edit)
        {
            continue;
        }
        for (int t = 0; t < static_cast<int>(data->tokenRanges.size()); ++t)
        {
            if (charIndex >= data->tokenRanges[t].first && charIndex < data->tokenRanges[t].second)
            {
                return {p, t};
            }
        }
    }
    return {};
}

/// Mark (or unmark) a token's background.
static void markToken(const PopupInteraction::WordPosition &at, bool on)
{
    RECORD_CALL();
    if (!at.valid() || at.popup >= static_cast<int>(g_ocrPopups.size()))
    {
        return;
    }
    const auto *data = popupData(g_ocrPopups[at.popup]);
    if (data == nullptr || data->hEdit == nullptr || at.token >= static_cast<int>(data->tokenRanges.size()))
    {
        return;
    }
    const auto [begin, end] = data->tokenRanges[at.token];
    SendMessageW(data->hEdit, EM_SETSEL, begin, end);
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(CHARFORMAT2W);
    cf.dwMask = CFM_BACKCOLOR;
    if (on)
    {
        cf.crBackColor = kPinnedBack;
    }
    else
    {
        cf.dwEffects = CFE_AUTOBACKCOLOR;
    }
    SendMessageW(data->hEdit, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf));
    SendMessageW(data->hEdit, EM_SETSEL, -1, 0);
}

static void pinWord(const PopupInteraction::WordPosition &at)
{
    RECORD_CALL();
    markToken(g_pinned, false);
    g_pinned = at;
    g_shown = at;
    g_pinActive = true;
    markToken(g_pinned, true);
}

static void unpinWord()
{
    RECORD_CALL();
    markToken(g_pinned, false);
    g_pinned = {};
    g_pinActive = false;
}

/// Whether the card is pinned. A pin lasts as long as the card: once it
/// closes (Esc, or its own window), pointing at words opens cards again.
static bool wordPinned()
{
    RECORD_CALL();
    if (g_pinActive && kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Lookup)
    {
        unpinWord();
    }
    return g_pinActive;
}

bool stepOcrWord(int step)
{
    RECORD_CALL();
    std::vector<std::vector<bool>> words;
    words.reserve(g_ocrPopups.size());
    for (HWND popup : g_ocrPopups)
    {
        std::vector<bool> flags;
        if (const auto *data = popupData(popup))
        {
            for (const auto &[begin, end] : data->tokenRanges)
            {
                flags.push_back(PopupInteraction::isWord(PopupText::stripSeparators(data->wtext, begin, end)));
            }
        }
        words.push_back(std::move(flags));
    }
    const bool cardOpen = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup;
    const auto next = PopupInteraction::stepWord(words, cardOpen ? g_shown : PopupInteraction::WordPosition{}, step);
    if (!next.valid())
    {
        return false;
    }
    auto *data = popupData(g_ocrPopups[next.popup]);
    // Word by word: no construction spans, so each word gets its own card
    // rather than the pattern it belongs to.
    const int begin = data->tokenRanges[next.token].first;
    if (!executeDecision(data, PopupInteraction::onClick(data->wtext, begin, {}, data->tokenRanges)))
    {
        return false;
    }
    pinWord(next);
    return true;
}

// Subclass proc for the EDIT control to intercept Enter (send snippet) and Escape
static LRESULT CALLBACK EditSubclassProc(HWND hEdit, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR /*uIdSubclass*/,
                                         DWORD_PTR dwRefData)
{
    RECORD_CALL();
    auto *data = reinterpret_cast<OcrPopupUserData *>(dwRefData);

    // Spans in the form the policy layer expects.
    auto policySpans = [data]()
    {
        std::vector<PopupInteraction::Span> spans;
        if (data)
        {
            spans.reserve(data->constructions.size());
            for (const auto &span : data->constructions)
            {
                spans.push_back({span.begin, span.end, span.surface});
            }
        }
        return spans;
    };
    auto execute = [data](const PopupInteraction::Decision &decision) { return executeDecision(data, decision); };

    // Space and Shift+Space step through the words, when a popup has the
    // keyboard; the card handles them the same way when it has.
    if (msg == WM_KEYDOWN && data && wParam == VK_SPACE)
    {
        stepOcrWord((GetKeyState(VK_SHIFT) & 0x8000) != 0 ? -1 : 1);
        return 0;
    }
    if (msg == WM_CHAR && wParam == L' ')
    {
        return 0; // the step above is the whole of what Space does
    }

    if (msg == WM_KEYDOWN && data)
    {
        const bool inLookup = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup;
        const auto decision = PopupInteraction::onKey(static_cast<unsigned>(wParam), inLookup, data->text);
        if (decision.action != PopupInteraction::Action::None)
        {
            execute(decision);
            return 0;
        }
    }

    // Click a token → word info; a click inside an underlined construction
    // looks up the whole pattern instead of one morpheme of it (#271, #277).
    if (msg == WM_LBUTTONDOWN && data)
    {
        const int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        const int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        const int charIndex = charIndexAtPoint(hEdit, mx, my);
        if (execute(PopupInteraction::onClick(editText(hEdit), charIndex, policySpans(), data->tokenRanges)))
        {
            pinWord(positionOf(hEdit, charIndex)); // the card stays on this word
        }
        // Fall through so the control still handles caret/selection.
    }

    // Plain hover (no modifier) opens the card; the policy debounces so
    // sweeping across one word does not re-issue lookups. Not while the
    // card is pinned to a clicked word.
    if (msg == WM_MOUSEMOVE && data && !wordPinned())
    {
        // Decode cursor position (signed to handle multi-monitor negatives).
        const int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        const int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        const int charIndex = charIndexAtPoint(hEdit, mx, my);
        if (execute(PopupInteraction::onHover(editText(hEdit), charIndex, policySpans(), data->lastHoveredWord,
                                              data->tokenRanges)))
        {
            g_shown = positionOf(hEdit, charIndex);
        }
    }

    // Let the EDIT handle everything else (selection, Ctrl+C, etc.)
    return DefSubclassProc(hEdit, msg, wParam, lParam);
}

static LRESULT CALLBACK OcrPopupProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    RECORD_CALL();
    auto *data = reinterpret_cast<OcrPopupUserData *>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    switch (msg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);

        // Green border
        HPEN pen = CreatePen(PS_SOLID, 2, RGB(0, 255, 100));
        HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
        HBRUSH oldBr = static_cast<HBRUSH>(SelectObject(hdc, GetStockObject(NULL_BRUSH)));
        Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPen);
        DeleteObject(pen);

        EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
    {
        // Dark background + white text for the child EDIT control
        HDC hdcEdit = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdcEdit, RGB(255, 255, 255));
        SetBkColor(hdcEdit, RGB(20, 20, 20));
        if (data && data->hBgBrush)
        {
            return reinterpret_cast<LRESULT>(data->hBgBrush);
        }
        return reinterpret_cast<LRESULT>(GetStockObject(BLACK_BRUSH));
    }
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:
    {
        // Click on the border area (outside EDIT) → look up the whole line
        if (data)
        {
            LOG_DEBUG("Clicked OCR popup: {}\n", data->text);
            requestWordInfo(data->text);
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE)
        {
            if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
            {
                SnippetProcessor::get().clearSnippet();
                kaiwaCurrentMode.store(kaiwaLookupReturnMode.load(std::memory_order_relaxed),
                                       std::memory_order_relaxed);
            }
            else
            {
                kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            }
            return 0;
        }
        break;
    case WM_NCDESTROY:
        if (data)
        {
            if (data->hFont)
            {
                DeleteObject(data->hFont);
            }
            if (data->hBgBrush)
            {
                DeleteObject(data->hBgBrush);
            }
            // hEdit is a child and destroyed automatically
            delete data;
            SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0);
        }
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static void registerOcrPopupClass()
{
    RECORD_CALL();
    if (g_ocrPopupRegistered)
    {
        return;
    }
    WNDCLASSEXW wc = {sizeof(WNDCLASSEXW)};
    wc.lpfnWndProc = OcrPopupProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = OCR_POPUP_CLASSW;
    RegisterClassExW(&wc);
    g_ocrPopupRegistered = true;
}

bool hasOcrPopups()
{
    return !g_ocrPopups.empty();
}

void destroyOcrPopups()
{
    RECORD_CALL();
    const bool had = !g_ocrPopups.empty();
    for (HWND hw : g_ocrPopups)
    {
        DestroyWindow(hw);
    }
    g_ocrPopups.clear();
    g_lastResultSignature.clear();
    // The windows that held them are gone; nothing to unmark.
    g_pinActive = false;
    g_pinned = {};
    g_shown = {};
    if (had)
    {
        requestDismissHotkey(false); // release the global ESC grab (#278)
    }
#ifdef KAIWA_HAS_PADDLEOCR
    hasCachedOcrResult = false;
#else
    g_lastLegacyResultId.clear();
#endif
}

static HWND createOcrPopup(int x, int y, int w, int h, const std::string &text, const std::string &displayText,
                           bool vertical)
{
    RECORD_CALL();
    registerOcrPopupClass();

    auto *data = new OcrPopupUserData();
    data->text = text; // raw text — used for snippet lookup
    data->vertical = vertical;

    // Display segmentation: scan-merged word-level chunks (認めました whole,
    // ならない as the lexicalized expression); tokenizer output as fallback,
    // raw text as last resort.
    const std::string merged = scanMergedDisplay(text);
    const std::string display = !merged.empty() ? merged : (displayText.empty() ? text : displayText);
    // The separators come out of the STRING and go into ranges. Drawing them
    // made the overlay one space per boundary wider than the source, drifting
    // further right with every token and forcing every glyph smaller to fit.
    // Tokens first and the vertical layout after: laid out first, every
    // glyph was its own token (field report, 2026-09-25).
    auto collapsed = PopupText::collapseTokenSeparators(utf8ToWide(display));
    if (vertical)
    {
        collapsed = PopupText::verticalizeTokens(collapsed);
    }
    data->wtext = collapsed.text;
    data->tokenRanges = collapsed.tokens;

    // ── Font height: measured, not estimated (field request 2026-09-06) ──
    //
    // The overlay should be the size of the text underneath it, so the search
    // starts at the box's own height - that IS the original glyph height -
    // and shrinks only when what will actually be drawn is too wide for the
    // box.
    //
    // What replaced: dividing the box width by utf8CharCount(text). The string
    // that gets drawn is `data->wtext`, the scan-merged display, which carries
    // a space between every token, so the old rule sized for a shorter string
    // than it drew and overflowed to the right. It also assumed square glyphs,
    // which is true of CJK and wrong for the dates and Latin headlines in the
    // same screenshot.
    // lfWidth 0 means "the font's own aspect". A non-zero value stretches or
    // condenses the glyphs, which is how the overlay is made to span the box
    // without changing how tall the characters are.
    const auto makeFont = [](int height, int width)
    {
        return CreateFontW(height, width, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Noto Sans JP");
    };

    // The child's inset matches the padding createPopupFromBox adds around the
    // recognised box (kBoxPad), so the text origin lands exactly on the box's
    // own left edge instead of a pixel inside it.
    constexpr int kBorder = 4;

    // Fit to the area the text is actually DRAWN in, which is the RichEdit
    // child's client rectangle - not the window.
    //
    // The window is the recognised box plus kBoxPad on every side, and the
    // child is then inset by kBorder, so the drawing area comes back to
    // exactly the recognised box. Sizing against `w` instead measured against
    // something kBorder*2 = 8px wider than anything could be drawn in, and
    // the old `* 99 / 100` recovered one percent of that - a rounding fudge
    // standing in for a fixed 8px error.
    //
    // 8px is nothing on a 400px headline and a fifth of a 40px furigana box,
    // which is why this reads as "small fonts are misscaled" rather than as a
    // general overflow. It bites harder now than it used to: text that is
    // stretched to fill its target hits that target every time, where text
    // that was only ever shrunk to fit usually stopped short of it.
    const int targetW = (std::max)(1, w - kBorder * 2);
    const int targetH = (std::max)(1, h - kBorder * 2);
    int fontH = (std::max)(8, targetH);
    int fontW = 0;

    if (HDC screen = GetDC(nullptr); screen != nullptr)
    {
        // Vertical text is one glyph per line, so it must be measured
        // multi-line; horizontal is one line and must never wrap during
        // measurement or the height check would pass at any width.
        const UINT flags = DT_CALCRECT | DT_NOPREFIX | (vertical ? 0u : DT_SINGLELINE);
        const auto measureAt = [&](int height, int width) -> std::pair<int, int>
        {
            HFONT probe = makeFont(height, width);
            if (probe == nullptr)
            {
                return {0, 0};
            }
            HGDIOBJ previous = SelectObject(screen, probe);
            RECT rc{0, 0, 0, 0};
            DrawTextW(screen, data->wtext.c_str(), static_cast<int>(data->wtext.size()), &rc, flags);
            SelectObject(screen, previous);
            DeleteObject(probe);
            return {static_cast<int>(rc.right - rc.left), static_cast<int>(rc.bottom - rc.top)};
        };
        const auto measureNatural = [&](int height) { return measureAt(height, 0); };

        if (vertical)
        {
            // A column of single glyphs: its width is one character and there
            // is nothing to span. Size it the way it always was.
            fontH = PopupText::fitFontHeight(targetW, targetH, measureNatural);
        }
        else
        {
            // Height comes from the BOX, not from whatever also happens to fit
            // the width - the box's height is the original glyph height, and
            // matching it is most of what makes the overlay look like the text
            // it covers. Width is then stretched to span the box, so the first
            // and last glyphs sit on its edges instead of the string being
            // left-aligned and drifting off the source (field report,
            // 2026-09-10).
            constexpr int kUnbounded = 1 << 24; // height-only search
            fontH = PopupText::fitFontHeight(kUnbounded, targetH, measureNatural);

            const auto [naturalW, naturalH] = measureAt(fontH, 0);
            (void)naturalH;

            int naturalAvg = 0;
            if (HFONT probe = makeFont(fontH, 0); probe != nullptr)
            {
                HGDIOBJ previous = SelectObject(screen, probe);
                TEXTMETRICW tm{};
                if (GetTextMetricsW(screen, &tm))
                {
                    naturalAvg = static_cast<int>(tm.tmAveCharWidth);
                }
                SelectObject(screen, previous);
                DeleteObject(probe);
            }

            fontW = PopupText::fitFontWidth(targetW, naturalW, naturalAvg,
                                            [&](int avg) { return measureAt(fontH, avg).first; });

            // Condensing has a floor, and past it the glyphs stop being
            // readable. When the text is still too wide there, fall back to
            // the old behaviour and shrink it bodily - an unreadable overlay
            // that lines up perfectly has aligned nothing.
            if (fontW == 0 && naturalW > targetW)
            {
                fontH = PopupText::fitFontHeight(targetW, targetH, measureNatural);
            }
        }
        ReleaseDC(nullptr, screen);
    }

    data->hFont = makeFont(fontH, fontW);

    data->hBgBrush = CreateSolidBrush(RGB(20, 20, 20));
    data->hEdit = nullptr;

    // Never activate: result popups must not pull the video out of the
    // foreground. ESC is delivered by the global dismiss hotkey instead (#278).
    HWND hw =
        CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE, OCR_POPUP_CLASSW, L"",
                        WS_POPUP | WS_VISIBLE, x, y, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);

    if (hw)
    {
        SetWindowLongPtrW(hw, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
        // Popup translucency from ocr.overlay.opacity_results (#284 — the
        // setting used to be read under a key that never existed).
        const float resultOpacity = std::clamp(getResultOpacity(), 0.2f, 1.0f);
        SetLayeredWindowAttributes(hw, 0, static_cast<BYTE>(resultOpacity * 255.0f), LWA_ALPHA);

        // kBorder is declared above, beside the font sizing that has to agree
        // with it: the two were the same number written twice, and the sizing
        // used a different one.
        // ES_LEFT, not ES_CENTER: centring splits any width difference between
        // the drawn string and the box in half and pays it as a left indent, so
        // the overlay sits beside the text it covers rather than on it. That is
        // what made a change REMOVING width look worse (field report,
        // 2026-09-06). Vertical text keeps centring - there each line is one
        // glyph and the column belongs in the middle.
        DWORD editStyle = WS_CHILD | WS_VISIBLE | ES_READONLY | (vertical ? ES_CENTER : ES_LEFT);
        if (vertical)
        {
            editStyle |= ES_MULTILINE;
        }
        HWND hEdit = CreateWindowExW(0, kRichEditClass, data->wtext.c_str(), editStyle, kBorder, kBorder,
                                     w - kBorder * 2, h - kBorder * 2, hw, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (hEdit)
        {
            data->hEdit = hEdit;
            SendMessageW(hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(data->hFont), TRUE);
            // No inset of its own: every pixel between the box edge and the
            // first glyph is a pixel of misalignment.
            SendMessageW(hEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(0, 0));
            // Dark background via RichEdit message (works even if kRichEditClass == L"EDIT").
            SendMessageW(hEdit, EM_SETBKGNDCOLOR, 0, RGB(20, 20, 20));
            // Per-token colors.
            applyTokenColors(hEdit, data->tokenRanges);

            // Grammar constructions (issue #271): find patterns in the raw
            // line, map their surfaces into the display text, underline them.
            // Pure catalogue scan — no dictionary I/O; UI thread is where the
            // Lua context already lives.
            {
                static Grammar::ConstructionFinder constructionFinder;
                for (const auto &match : constructionFinder.find(text))
                {
                    const auto span = findSpanInDisplayText(data->wtext, utf8ToWide(match.surface));
                    if (span.first >= 0)
                    {
                        data->constructions.push_back({span.first, span.second, match.surface});
                        LOG_DEBUG("Construction '{}' [{}..{}) in popup\n", match.name, span.first, span.second);
                    }
                }
                applyConstructionUnderlines(hEdit, data->constructions);
            }

            // Subclass EDIT/RichEdit to handle ESC / Enter / Alt+hover
            SetWindowSubclass(hEdit, EditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(data));
        }

        g_ocrPopups.push_back(hw);
    }
    else
    {
        if (data->hFont)
        {
            DeleteObject(data->hFont);
        }
        if (data->hBgBrush)
        {
            DeleteObject(data->hBgBrush);
        }
        delete data;
    }

    return hw;
}

// Helper: compute bounding box and create a popup for one OCR item
static void createPopupFromBox(float originX, float originY, float p0x, float p0y, float p1x, float p1y, float p2x,
                               float p2y, float p3x, float p3y, const std::string &text, const std::string &displayText,
                               bool vertical)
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

    int w = static_cast<int>(right - left);
    int h = static_cast<int>(bottom - top);
    if (w <= 0 || h <= 0)
    {
        return;
    }

    // The engine says which way the text runs (spec 025 FR-013): it decided
    // that when it recognised the region, and this used to re-derive it
    // from the box with the same ratio.
    int numChars = utf8CharCount(text.c_str());
    const bool isVertical = vertical && (numChars >= 2);

    createOcrPopup(static_cast<int>(left), static_cast<int>(top), w, h, text, displayText, isVertical);
}

void presentOcrResult(bool takeFocus)
{
    RECORD_CALL();
#ifdef KAIWA_HAS_PADDLEOCR
    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
    if (!ocrMgr.hasResult())
    {
        return;
    }

    const auto region = ocrMgr.lastCaptureRegion();
    auto result = ocrMgr.popResult();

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
    }
    for (const std::size_t i : PopupText::readingOrder(boxes))
    {
        const auto &item = cachedOcrResult.items[i];
        if (item.confidence < 0.3f)
        {
            continue;
        }
        if (item.polygon.size() < 4)
        {
            continue;
        }
        // Only Japanese is read: a box of English UI text, a score or
        // noise is not shown at all (field report, 2026-09-24).
        if (!PopupText::hasJapanese(item.text))
        {
            LOG_DEBUG("[OCR] Box[{}] skipped, no Japanese: {}\n", i, item.text);
            continue;
        }

        LOG_INFO("[OCR] Box[{}] text: {}\n", i, item.text);

        createPopupFromBox(static_cast<float>(cachedOcrRegion.x), static_cast<float>(cachedOcrRegion.y),
                           item.polygon[0].x, item.polygon[0].y, item.polygon[1].x, item.polygon[1].y,
                           item.polygon[2].x, item.polygon[2].y, item.polygon[3].x, item.polygon[3].y, item.text,
                           item.display_text, item.vertical);
    }
    // Popups exist → arm the global ESC dismiss hotkey (no focus is ever
    // taken); nothing recognized → say so instead of vanishing silently.
    if (!g_ocrPopups.empty())
    {
        // The one number a learner feels on this path, from the moment the
        // capture was submitted (the selection drag before it is theirs).
        // Spec 025 SC-004 is judged on this line, before and after.
        LOG_INFO("Capture: {} popup(s) on screen {:.0f} ms after the capture was submitted\n", g_ocrPopups.size(),
                 (glfwGetTime() - g_statusStartedAt) * 1000.0);
        hideCaptureStatus();
        requestDismissHotkey(true);
        // The popups are up; the user is about to point at a word in one.
        // Start building those cards now, so the hover finds them ready.
        SnippetProcessor::get().prefetch(prefetchLookups());

        // The focus tour: where the words are. Every popup holds Japanese
        // now, so there is something to go on with.
        TourAnchors::provide(std::string(Tour::Anchor::OcrPopups), popupsArea);
        FocusTour::note(Tour::Event::WordsRecognised);
    }
    else
    {
        // Say which: nothing read at all, or only text that is not Japanese.
        const bool readSomething =
            std::any_of(cachedOcrResult.items.begin(), cachedOcrResult.items.end(),
                        [](const auto &item) { return item.confidence >= 0.3f && !item.text.empty(); });
        g_awaitingResult = false;
        showStatus(KaiwaUI::Text::wide(
                       KaiwaUI::Text::tr(readSomething ? "capture.status.no_japanese" : "capture.status.no_text")),
                   true, 2.5);
        FocusTour::noteNoJapanese();
    }
    (void)takeFocus;
#else
    (void)takeFocus;
#endif
}

void drawOCR_Results()
{
    RECORD_CALL();
    // Hide the overlay — native popup windows handle the display
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
    {
        glfwSetWindowOpacity(overlayWindow, 0.0f);
    }

#ifdef KAIWA_HAS_PADDLEOCR
    presentOcrResult(/*takeFocus=*/true);
#else
    OCRProcessor &ocrProcessor = OCRProcessor::get();
    OCRResult result = ocrProcessor.getResult();
    if (!result.id.empty() && result.id != g_lastLegacyResultId)
    {
        destroyOcrPopups();
        g_lastLegacyResultId = result.id;

        for (size_t i = 0; i < result.results.size(); ++i)
        {
            const auto &item = result.results[i];
            if (item.confidence < 0.3f)
            {
                continue;
            }
            if (item.box.size() < 4)
            {
                continue;
            }

            // The legacy result carries no direction; the box's shape stands
            // in, by the engine's own rule.
            const float legacyW = (std::max)({item.box[0].x, item.box[1].x, item.box[2].x, item.box[3].x}) -
                                  (std::min)({item.box[0].x, item.box[1].x, item.box[2].x, item.box[3].x});
            const float legacyH = (std::max)({item.box[0].y, item.box[1].y, item.box[2].y, item.box[3].y}) -
                                  (std::min)({item.box[0].y, item.box[1].y, item.box[2].y, item.box[3].y});
            createPopupFromBox(static_cast<float>(result.request.initial_x),
                               static_cast<float>(result.request.initial_y), item.box[0].x, item.box[0].y,
                               item.box[1].x, item.box[1].y, item.box[2].x, item.box[2].y, item.box[3].x, item.box[3].y,
                               item.text, tokenizeForDisplay(item.text),
                               Kaiwa::OCR::isVerticalTextCrop(static_cast<int>(legacyH), static_cast<int>(legacyW)));
        }

        if (!g_ocrPopups.empty())
        {
            requestDismissHotkey(true);
        }
    }
#endif
}
