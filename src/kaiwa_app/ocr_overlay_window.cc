#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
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
#include "ocr_popups.hpp"
#include "focus_tour.hpp"
#include "tour_anchors.hpp"
#include "tour_script.hpp"
#include "logger/log.hpp"

#include <algorithm>
#include <mutex>
#include <thread>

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

static constexpr float kDefaultSelectionOpacity = 0.3f;

static float getSelectionOpacity()
{
    // Key must match basic_settings.yml (ocr.overlay.*) — the old flat keys
    // never existed there, so the shipped values were dead (#284).
    return Settings::SettingsManager::get().getFloat("ocr.overlay.opacity_selection", kDefaultSelectionOpacity);
}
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

bool hasOcrPopups()
{
    return KaiwaUI::Popups::any();
}

bool stepOcrWord(int step)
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
#else
    g_lastLegacyResultId.clear();
#endif
}

/// One popup's model (spec 025): the recognised box, which way it runs,
/// the raw line, and its words - the scan-merged display when the
/// dictionary is up (認めました whole, ならない as the lexicalised
/// expression), the tokenizer's words otherwise, the raw text as the last
/// resort - with the construction spans the grammar finds in the line.
static KaiwaUI::Popups::Model buildPopupModel(const KaiwaUI::PopupHost::Rect &box, const std::string &text,
                                              const std::string &displayText, bool vertical)
{
    RECORD_CALL();
    KaiwaUI::Popups::Model model;
    model.box = box;
    model.vertical = vertical;
    model.text = text;

    const std::string merged = scanMergedDisplay(text);
    const std::string display = !merged.empty() ? merged : (displayText.empty() ? text : displayText);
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
    static Grammar::ConstructionFinder constructionFinder;
    const bool sameText = joined == text;
    for (const auto &match : constructionFinder.find(text))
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
        const int span = static_cast<int>(model.spanSurfaces.size());
        bool covered = false;
        for (std::size_t w = 0; w < model.words.size(); ++w)
        {
            const std::size_t begin = starts[w];
            const std::size_t end = w + 1 < starts.size() ? starts[w + 1] : cp;
            if (begin < to && end > from && model.words[w].span < 0)
            {
                model.words[w].span = span;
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
    if (right - left <= 0.0f || bottom - top <= 0.0f)
    {
        return;
    }

    // The engine says which way the text runs (spec 025 FR-013): it decided
    // that when it recognised the region.
    const int numChars = utf8CharCount(text.c_str());
    const bool isVertical = vertical && (numChars >= 2);
    g_pendingModels.push_back(buildPopupModel(
        {static_cast<int>(left), static_cast<int>(top), static_cast<int>(right), static_cast<int>(bottom)}, text,
        displayText, isVertical));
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
        boxes.back().vertical = item.vertical; // the engine's decision (R8)
    }
    g_pendingModels.clear();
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
        hideCaptureStatus();
        requestDismissHotkey(true);
        // The popups are up; the user is about to point at a word in one.
        // Start building those cards now, so the hover finds them ready.
        SnippetProcessor::get().prefetch(KaiwaUI::Popups::prefetchLookups());

        // The focus tour: where the words are. Every popup holds Japanese
        // now, so there is something to go on with.
        TourAnchors::provide(std::string(Tour::Anchor::OcrPopups), KaiwaUI::Popups::area);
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
    // Hide the overlay - the popup host window handles the display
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

        KaiwaUI::Popups::present(std::move(g_pendingModels));
        g_pendingModels.clear();
        if (KaiwaUI::Popups::any())
        {
            requestDismissHotkey(true);
        }
    }
#endif
}
