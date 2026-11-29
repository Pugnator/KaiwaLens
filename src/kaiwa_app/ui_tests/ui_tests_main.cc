/**
 * @file ui_tests_main.cc
 * @brief KaiwaLens's interface tests via Dear ImGui Test Engine (#376).
 *
 * KaiwaLens's screens - the word card, the popups, the reading strip, the
 * update prompt, Settings, the tour, the welcome screen, the menu - hosted
 * in-process, driven through ImGuiTestEngine (items addressed by label, kanji
 * included), and a nonzero exit when a test fails. It needs the corpus
 * installed, like the application.
 *
 * Between tests they rest in Idle, as the application does (spec 029,
 * research R2): nothing of the product is drawn, and restHost() puts the
 * window back the way the next test expects it.
 *
 * License note (#292): imgui_test_engine is used under the Dear ImGui
 * Test Engine License - free for individuals, open source and entities
 * under $2M turnover; see src/kaiwa_app/imgui_test_engine/LICENSE.txt.
 */

#include "screen_text/session.hh"
#include "screen_text/badge.hh"
#include "screen_text/reader.hh"
#include "host_window.hh"
#include <memory>
#include "tour/tour_keys.hh"
#include "tour/tour_window.hh"
#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include "window_show.hh"

#include <cinttypes>
#include <cstdint>
#include <vector>
#include <mutex>

#include "imgui_te_engine.h"
#include "imgui_te_context.h"
#include "imgui_te_ui.h"

#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "speech.hh"
#include "kaiwa_runtime.hh"
#include "kaiwa_snippet.hh"
#include "reading_strip_window.hh"
#include "hear_layout.hh"
#include "watch_screenshot.hh"
#include "watch_window.hh"
#include "watch_tuning.hh"
#include "watch_stability.hh"
#include "watch_words.hh"
#include "screen_text/annotator.hh"
#include "watch_frames.hh"
#include "popup_text.hh"
#include "jtext/jtext_widget.hh"
#include "jtext/vertical_font.hh"
#include "ocr_popups.hh"
#include "card_body.hh"
#include "nihongo/kanji_similarity.hh"
#include "known_words.hh"
#include "user_notes.hh"
#include "kanji_stroke_draw.hh"
#include "kanji_stroke_widget.hh"

/// What the strip reported on its last draw in this host (spec 025 T015).
static KaiwaUI::Strip::Hover g_lastStripHover;
#include "settings/manager.hh"
#include "dicts/dict_mgmt.hh"
#include "welcome_window.hh"
#include "menu_window.hh"
#include "tray.hh"
#include "capture_toast.hh"
#include "tour_script.hh"
#include "ui_text.hh"
#include "window_identity.hh"
#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/overlay.hh"
#include "kaiwa/platform/display.hh"
#include "logger/log.hpp"
#include "lookup_log.hh"
#include "nihongo/grammar/constructions.hh"
#include "nihongo/grammar/stemmer_base.hh"
#include "nihongo/grammar/word_analyzer.hh"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <algorithm>
#include <functional>
#include <string_view>

#include "app_fonts.hh"
#include "card_details.hh"
#include "ui_tasks.hh"
#include "metrics/profiler.hh"

/* ── The app globals kaiwa_app's screens expect (window.cc defines them in
 * the application). Idle is the rest between tests, as in the application. */
std::atomic<KaiwaMode> kaiwaCurrentMode{KaiwaMode::Idle};
std::atomic<bool> kaiwaWatchOn{false};
std::atomic<bool> kaiwaHearSession{false};
std::atomic<bool> kaiwaHearSelecting{false};

// Stubs for the two bits of kaiwa_app the word card reaches for and this
// host has no business providing. Speech is deliberately inert: a UI test
// that talks is a UI test nobody runs twice, and the card's layout - which
// is what #385 was about and what these tests watch - does not depend on a
// voice existing. getGlobalMousePosX lives in window.cc, which would drag
// the whole tray and capture stack in behind it.
namespace KaiwaUI::Speech
{
VoiceAvailability japaneseVoiceAvailability()
{
    return VoiceAvailability::Absent;
}
const char *synthesisedLabel()
{
    return "synthesised";
}
bool speakJapanese(const std::string &)
{
    return false;
}
} // namespace KaiwaUI::Speech

// The screen text cache's mode is the real one here (spec 067 T064), on a
// screen the tests give it (Session::startForTests). This host has no
// recogniser, so its reads go here and never come back: a test that needs a
// line puts it in the cache itself.
std::atomic<bool> kaiwaPickWord{false};
std::atomic<bool> kaiwaCardWithoutFocus{false};
namespace Kaiwa::ScreenText::Reader
{
bool ready()
{
    return false; // start() refuses: only startForTests() turns the mode on here
}
void setResultCallback(std::function<void(uint64_t, Kaiwa::OCR::OCREngineResult &&)>)
{
}
void submit(uint64_t, const Platform::Image &)
{
}
int32_t timeoutMs()
{
    return 5000;
}
} // namespace Kaiwa::ScreenText::Reader

void getGlobalMousePosX(GLFWwindow *window, double *x, double *y)
{
    RECORD_CALL();
    glfwGetCursorPos(window, x, y);
}

/// Lens Mode closes a hover card as Escape would (window.cc, not linked here:
/// it brings the capture stack). Here a card is all there is to close.
void dismissWithEscape()
{
    RECORD_CALL();
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
    {
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    }
}

/// The card asks which monitor to keep itself on. One answer is as good as
/// another here - the tests watch where the card sits inside its host, not
/// where the host sits on a desk.
GLFWmonitor *getMonitorAtCursor()
{
    return glfwGetPrimaryMonitor();
}

/// The card's Space steps through the capture's word popups. The capture
/// stack (ocr_overlay_window.cc) is not linked here, but the popups are
/// (spec 025): the kaiwa_popups tests present them headless, and the card
/// steps through them as it does in the app.
bool hasOcrPopups()
{
    return KaiwaUI::Popups::any();
}
bool stepOcrWord(int32_t step)
{
    return KaiwaUI::Popups::step(step);
}
std::atomic<KaiwaMode> kaiwaLookupReturnMode{KaiwaMode::Idle};
/// Tests that could not run on this system yet, each with its reason and
/// the story that lifts it (spec 026 T047).
std::mutex g_skipMutex;
std::vector<std::string> g_skips;

void noteSkip(const char *reason, const char *story)
{
    RECORD_CALL();
    const std::string line = std::string(reason) + " (lifted by " + story + ")";
    (void)std::fprintf(stderr, "skipped: %s\n", line.c_str());
    std::lock_guard lock(g_skipMutex);
    g_skips.push_back(line);
}

/// A test that cannot run on this system yet says so, and which story lifts
/// it. The summary lists every skip; a skip fails the run on Windows, where
/// every test must run, and everywhere once KAIWA_UI_PORT_COMPLETE=1 (T089).
/// Inside a TestFunc: it returns from the test.
#define KAIWA_UI_SKIP(reason, story)                                                                                   \
    do                                                                                                                 \
    {                                                                                                                  \
        noteSkip(reason, story);                                                                                       \
        return;                                                                                                        \
    } while (0)

/// A window geometry for the loop to put back, set by a test. Tests run on
/// the engine's own thread, and resizing a window from there waits on the
/// main thread - which is waiting on the test: the host hung.
std::atomic<bool> g_restoreHostPending{false};
int32_t g_restoreHost[4] = {}; // x, y, width, height
std::atomic<bool> isAppRunning{true};
GLFWwindow *overlayWindow = nullptr;

// The tour's global keys come from the real hotkeys.cc now (linked for
// Settings), but its listener thread is never started here, so none is
// ever pressed: the tests press the caption's buttons instead.

/// The tests do not care where the window sits, only how big it is.
void centerWindowOnCursorMonitor(GLFWwindow *window, int32_t winW, int32_t winH)
{
    RECORD_CALL();
    glfwSetWindowSize(window, winW, winH);
}

namespace
{

/// 世界 — the word the card tests look up. A common noun with kanji, a
/// reading and several senses, so a card built from it has something in
/// every tab.
///
/// Escapes rather than the characters, and not as decoration: the version
/// of this that was written as a literal reached the dictionary
/// double-encoded and found nothing, which is indistinguishable on screen
/// from a card that failed to build. Bytes cannot be re-encoded by a save.
constexpr const char *kWorld = "\xe4\xb8\x96\xe7\x95\x8c";

/// Milliseconds counted in int64_t, which PRId64 prints: the count of
/// std::chrono::milliseconds is a long on Linux and a long long on Windows.
using MillisLL = std::chrono::duration<int64_t, std::milli>;

/// Yield frames until an item with @p label exists under the current ref.
/// The menu appears only after the corpus opens and the pool builds —
/// seconds, not frames — so every "is it there" check must be a wait, and
/// the budget is in MILLISECONDS. A frame budget measures the machine: this
/// suite renders roughly 2,700 frames a second, so what read as a generous
/// 3,000-frame wait was 1.1 s of work time on a fast run and 3.6 s on a slow
/// one, and tests passed or failed on that difference rather than on the
/// code.
bool waitForItem(ImGuiTestContext *ctx, const char *label, int32_t maxMs = 15000)
{
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count() <
           maxMs)
    {
        const ImGuiTestItemInfo info = ctx->ItemInfo(label, ImGuiTestOpFlags_NoError);
        if (info.ID != 0)
        {
            // The wait is the measurement. A wait that only ever reports
            // "timed out" leaves the budget a guess; this prints how long the
            // thing actually took, so the budget can be set from evidence.
            const auto ms = std::chrono::duration_cast<MillisLL>(std::chrono::steady_clock::now() - start);
            if (ms.count() > 1000)
            {
                (void)std::fprintf(stderr, "UI tests: '%s' appeared after %" PRId64 " ms\n", label, ms.count());
            }
            return true;
        }
        ctx->Yield();
    }
    const auto ms = std::chrono::duration_cast<MillisLL>(std::chrono::steady_clock::now() - start);
    (void)std::fprintf(stderr, "UI tests: '%s' did not appear within %" PRId64 " ms\n", label, ms.count());
    return false;
}

/// Whether @p inner is drawn entirely inside @p outer, naming the edge it
/// crosses when it is not.
///
/// This is the shape of every complaint this suite exists for. A window or a
/// widget put past the edge of the space it was given is not squeezed back
/// into view - the part outside is simply not drawn, and what the user sees
/// is a card with its title at the bottom of the frame and its contents
/// nowhere, or a tab strip that is not there at all. Both were reported as
/// "not aligned", and both are this predicate returning false.
bool rectFitsInside(const char *what, const ImRect &inner, const ImRect &outer)
{
    bool ok = true;
    const auto past = [&](const char *edge, float got, float limit)
    {
        (void)std::fprintf(stderr, "UI tests: %s is past the %s edge of its host (%.0f vs %.0f)\n", what, edge,
                           static_cast<double>(got), static_cast<double>(limit));
        ok = false;
    };
    if (inner.Min.x < outer.Min.x)
    {
        past("left", inner.Min.x, outer.Min.x);
    }
    if (inner.Min.y < outer.Min.y)
    {
        past("top", inner.Min.y, outer.Min.y);
    }
    if (inner.Max.x > outer.Max.x)
    {
        past("right", inner.Max.x, outer.Max.x);
    }
    if (inner.Max.y > outer.Max.y)
    {
        past("bottom", inner.Max.y, outer.Max.y);
    }
    return ok;
}

/// The rectangle an ImGui window occupies.
ImRect windowRect(const ImGuiWindow *window)
{
    return ImRect(window->Pos, ImVec2(window->Pos.x + window->Size.x, window->Pos.y + window->Size.y));
}

/// The rectangle the host gives its windows to live in.
ImRect hostRect(const ImGuiViewport *vp)
{
    return ImRect(vp->WorkPos, ImVec2(vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y));
}

/// Yield until the lookup behind the card has actually landed.
///
/// The card opens before its contents arrive - that is deliberate, the fast
/// pass publishes readings and meanings and examples follow - so a test that
/// wants a FULL card has to wait on the pipeline rather than on the window.
/// Asking the pipeline, not the screen: it is the thing that knows.
bool waitForCardContent(ImGuiTestContext *ctx, int32_t maxMs = 30000)
{
    const auto start = std::chrono::steady_clock::now();
    const auto elapsedMs = [&start]
    { return std::chrono::duration_cast<MillisLL>(std::chrono::steady_clock::now() - start).count(); };
    while (elapsedMs() < maxMs)
    {
        const auto info = SnippetProcessor::get().snapshot();
        if (info && info->ok && !info->getWords().empty())
        {
            if (elapsedMs() > 1000)
            {
                (void)std::fprintf(stderr, "UI tests: word info arrived after %" PRId64 " ms\n", elapsedMs());
            }
            return true;
        }
        ctx->Yield();
    }
    (void)std::fprintf(stderr, "UI tests: no word info after %" PRId64 " ms\n", elapsedMs());
    return false;
}

void showWordCardForTest(const char *utf8Word)
{
    SnippetProcessor::get().addSnippet(std::string(utf8Word));
    kaiwaCurrentMode.store(KaiwaMode::Lookup, std::memory_order_relaxed);
}

void hideWordCardForTest()
{
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
}

/// Open Settings' tab @p id ("tab_strip"): a setting is drawn only on its own
/// tab (owner, 2026-10-02), so a test opens the tab before looking for it.
void openSettingsTab(ImGuiTestContext *ctx, const char *id)
{
    ctx->ItemClick((std::string("//###KaiwaLensSettings/##settings_tabs/###") + id).c_str());
    ctx->Yield(2);
}

/// The update prompt over a screen: Settings behind it (spec 029 research
/// R2). In Idle the prompt takes its start-up path instead - fitted into a
/// window of its own - which only the_idle_update_prompt_is_its_own_window
/// asks for. These tests used to get a screen behind the prompt for free:
/// the game's.
void showPromptOverSettings(AppUpdateTestState state, const char *version)
{
    kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
    appUpdateSetStateForTests(state, version);
}

void hidePrompt()
{
    appUpdateSetStateForTests(AppUpdateTestState::None, "");
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
}

/// The dictionaries prompt over Settings at one step of its download (spec
/// 038), as showPromptOverSettings does for the update prompt.
void showDictionariesOverSettings(const PublishedCorpusView &fetch)
{
    CorpusOfferView required;
    required.required = "the corpus has no engine tables";
    required.downloadBytes = 318999415;
    setCorpusOfferForTests(required);
    setPublishedCorpusForTests(fetch);
    kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
    showDictionariesPrompt();
}

void hideDictionaries()
{
    hideDictionariesPromptForTests();
    setPublishedCorpusForTests(PublishedCorpusView{});
    setCorpusOfferForTests(CorpusOfferView{});
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
}

/// What rests between tests: nothing of the product. The game's window was
/// drawn here until spec 029, and every frame it also put the host back the
/// way screens leave it - Settings and the Anki browser end at opacity 0, the
/// Idle update prompt undecorates the window - so the next test found a
/// usable window. The host does that itself now (research R2).
void restHost()
{
    kaiwaClearToGround();
    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    if (glfwGetWindowAttrib(overlayWindow, GLFW_RESIZABLE) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);
    }
    if (glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH) == GLFW_TRUE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    }
    if (glfwGetWindowOpacity(overlayWindow) < 1.0f)
    {
        glfwSetWindowOpacity(overlayWindow, 1.0f);
    }
}

/// Auto Text Tracking on a known screen (spec 067 T064): Session::startForTests
/// gives a monitor read in full, holding line(), with the pointer and the held
/// key the test's, never the desk's. Hovering alone would open a card too
/// (spec 068 D3), so it is off while a fixture lives; the tests are about the key.
struct ScreenTextFixture
{
    static constexpr Kaiwa::ScreenText::Rect kMonitor{0, 0, 1280, 800};

    /// 日本語を勉強する, one line at (100,100), 300 wide: 日 starts it.
    static Kaiwa::ScreenText::CacheLine line()
    {
        Kaiwa::ScreenText::CacheLine l;
        l.bounds = {100, 100, 300, 30};
        l.polygon = {{{100, 100}, {400, 100}, {400, 130}, {100, 130}}};
        l.text = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x82\x92\xE5\x8B\x89\xE5\xBC\xB7\xE3\x81\x99\xE3\x82\x8B";
        l.confidence = 0.95f;
        return l;
    }
    static void start()
    {
        Kaiwa::ScreenText::Session::get().startForTests(kMonitor, {line()});
    }

    int32_t savedHover = Settings::SettingsManager::get().getInt("ocr.screen_text.hover_ms", 500);
    ScreenTextFixture()
    {
        Settings::SettingsManager::get().setInt("ocr.screen_text.hover_ms", 0);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    }
    ~ScreenTextFixture()
    {
        Kaiwa::ScreenText::Session::get().stop();
        Settings::SettingsManager::get().setInt("ocr.screen_text.hover_ms", savedHover);
    }
    ScreenTextFixture(const ScreenTextFixture &) = delete;
    ScreenTextFixture &operator=(const ScreenTextFixture &) = delete;
};

/// Lets frames run until @p done, or about @p seconds of wall time; whether it
/// got there. Wall time, because the session's own waits are (a lookup gives
/// up after 3 s): in fast mode the engine's clock runs ahead of the wall, and
/// a wait counted in it reaches the engine's watchdog first.
bool waitWallClock(ImGuiTestContext *ctx, float seconds, const std::function<bool()> &done)
{
    const auto until =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int64_t>(seconds * 1000));
    while (!done() && std::chrono::steady_clock::now() < until)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        ctx->Yield(); // one frame: posted tasks run, the toast draws
    }
    return done();
}

/// Captures of the host's own rendering, for a person to look at (spec 024:
/// what a translated screen looks like). A test asks for one by name; the
/// loop takes it right after rendering the frame, from this window's own
/// back buffer. Nothing outside this window can end up in it, which is the
/// point of the constitution's capture rule (Automation safety). PrintWindow,
/// which that rule names, returns an all-white bitmap for this OpenGL window
/// (measured 2026-09-23 on all ten screens), so reading our own framebuffer
/// is the narrower way to the same guarantee. Written as a BMP: no encoder.
std::string g_captureLanguage;
std::string g_captureName;  ///< requested, not yet taken
std::string g_capturedPath; ///< the last one taken, "" if it failed

/// The back buffer - this frame, before the swap - as a 32-bit BMP at
/// @p file. False, and no file, if there was no frame or the write failed.
bool writeBackBufferBmp(const std::filesystem::path &file)
{
    int32_t w = 0;
    int32_t h = 0;
    glfwGetFramebufferSize(overlayWindow, &w, &h);
    bool saved = false;
    if (w > 0 && h > 0)
    {
        std::vector<uint8_t> pixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        // BGRA, bottom row first: exactly the layout a 32-bit BMP stores.
        glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());

        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        // The BMP headers byte for byte, on any system (spec 026 T038):
        // BITMAPFILEHEADER and BITMAPINFOHEADER are Windows' names for them.
#pragma pack(push, 1)
        struct FileHeader
        {
            std::uint16_t type = 0x4D42; // "BM"
            std::uint32_t size = 0;
            std::uint16_t reserved1 = 0;
            std::uint16_t reserved2 = 0;
            std::uint32_t offBits = 0;
        };
        struct InfoHeader
        {
            std::uint32_t size = 40;
            std::int32_t width = 0;
            std::int32_t height = 0; // positive: bottom row first
            std::uint16_t planes = 1;
            std::uint16_t bitCount = 32;
            std::uint32_t compression = 0; // BI_RGB
            std::uint32_t sizeImage = 0;
            std::int32_t xPelsPerMeter = 0;
            std::int32_t yPelsPerMeter = 0;
            std::uint32_t clrUsed = 0;
            std::uint32_t clrImportant = 0;
        };
#pragma pack(pop)
        static_assert(sizeof(FileHeader) == 14 && sizeof(InfoHeader) == 40);
        InfoHeader info;
        info.width = w;
        info.height = h;
        FileHeader header;
        header.offBits = sizeof(FileHeader) + sizeof(InfoHeader);
        header.size = header.offBits + static_cast<std::uint32_t>(pixels.size());
        if (std::FILE *out = std::fopen(file.string().c_str(), "wb"))
        {
            // A short write is a capture that will not open: report none.
            const bool written = std::fwrite(&header, sizeof(header), 1, out) == 1 &&
                                 std::fwrite(&info, sizeof(info), 1, out) == 1 &&
                                 std::fwrite(pixels.data(), 1, pixels.size(), out) == pixels.size();
            const bool closed = std::fclose(out) == 0;
            if (written && closed)
            {
                saved = true;
            }
            else
            {
                std::filesystem::remove(file, ec);
            }
        }
    }
    return saved;
}

void takeRequestedCapture()
{
    if (g_captureName.empty())
    {
        return;
    }
    const std::filesystem::path file =
        std::filesystem::path("l10n-captures") / g_captureLanguage / (g_captureName + ".bmp");
    g_capturedPath = writeBackBufferBmp(file) ? file.string() : std::string();
    g_captureName.clear();
}

// ── A failing test's frame (spec 032 US2) ───────────────────────────
//
// The engine marks a test failed at the failing check itself. The loop
// looks once per frame, after rendering and before the swap, and saves the
// first frame after a test's first failure: the screen as the check saw
// it, before the test goes on and puts things back. One BMP per failing
// test in ui-test-failures/, named <group>__<name>.bmp, and the summary
// names it. A test still running when the run gives up gets its last
// frame the same way, as <group>__<name>__unfinished.bmp.
constexpr const char *kFailureDir = "ui-test-failures";

/// A run starts with no pictures from the last one.
void clearFailurePictures()
{
    std::error_code ec;
    std::filesystem::remove_all(kFailureDir, ec);
}

std::filesystem::path failurePicture(const ImGuiTest *t, const char *suffix = "")
{
    return std::filesystem::path(kFailureDir) / (std::string(t->Category) + "__" + t->Name + suffix + ".bmp");
}

/// Tests whose failure frame was taken (or tried) this run.
std::set<const ImGuiTest *> g_failureFramed;

/// Once per frame, before the swap: the frame of each newly failed test.
void takeFailureFrames(ImGuiTestEngine *engine, bool pastDeadline)
{
    ImVector<ImGuiTest *> all;
    ImGuiTestEngine_GetTestList(engine, &all);
    for (ImGuiTest *t : all)
    {
        if (t->Output.Status == ImGuiTestStatus_Error && g_failureFramed.insert(t).second)
        {
            (void)writeBackBufferBmp(failurePicture(t));
        }
        else if (pastDeadline && t->Output.Status == ImGuiTestStatus_Running)
        {
            (void)writeBackBufferBmp(failurePicture(t, "__unfinished"));
        }
    }
}

/// " -> path" for a saved picture, " (no frame to save)" otherwise.
std::string pictureNote(const std::filesystem::path &picture)
{
    std::error_code ec;
    return std::filesystem::exists(picture, ec) ? " -> " + picture.generic_string() : " (no frame to save)";
}

/// KAIWA_UI_TESTS_FAIL_ON_PURPOSE=<group>/<name>: that test fails at its
/// failHereOnPurpose() check, with its screen up, as a real failing check
/// would - to prove a failure leaves its picture (spec 018 T014). Read by
/// this test host only; no shipping program has it.
bool failHereOnPurpose(ImGuiTestContext *ctx)
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe) the program never writes its environment
    const char *wanted = std::getenv("KAIWA_UI_TESTS_FAIL_ON_PURPOSE");
    return wanted != nullptr && std::string(ctx->Test->Category) + "/" + ctx->Test->Name == wanted;
}

/// Asks the loop for a capture of the current screen and waits for it.
std::string captureHostWindow(ImGuiTestContext *ctx, const std::string &language, const std::string &name)
{
    g_captureLanguage = language;
    g_captureName = name;
    for (int32_t i = 0; i < 4 && !g_captureName.empty(); ++i)
    {
        ctx->Yield(1);
    }
    return g_capturedPath;
}

/// What a widget's label shows: the part before "##", which ImGui hides.
std::string visibleLabel(const char *label)
{
    const std::string_view full(label);
    return std::string(full.substr(0, full.find("##")));
}

// ── Stroke playback's render test (spec 032 T042) ──────────────────────
//
// Each playback step of four kanji is drawn into a window of the test's
// own, and the vertices it adds are hashed - positions to an eighth of a
// pixel from the drawing's corner, and colours - against
// tests/data/strokes/playback_hashes.txt. Geometry, not pixels: two runs
// of one build differ on edge pixels (spec 026 T050), the draw list does
// not. The file holds hashes only, no stroke data (KanjiVG is CC BY-SA).
bool g_recordStrokeHashes = false;

struct StrokeCase
{
    uint32_t cp;
    const char *name;
};
constexpr StrokeCase kStrokeCases[] = {
    {0x4E00, "one"}, {0x5927, "big"}, {0x98DF, "eat"}, {0x9B31, "gloom"}}; // 一 大 食 鬱

/// The steps a drawing of @p n strokes is checked at: none, half the first,
/// the first, the middle, half the last, all - each once (for 一 several
/// are the same step).
std::vector<double> strokeSteps(std::size_t n)
{
    const double last = static_cast<double>(n);
    const std::set<double> steps{0.0, 0.5, 1.0, std::floor(last / 2.0), last - 0.5, last};
    return {steps.begin(), steps.end()};
}

/// Set once the test has opened the dictionary search: the window draws
/// only then, so it never asks for strokes while the corpus opens.
bool g_strokeHashDraw = false;

std::map<std::string, std::string> g_strokeHashes; ///< "<cp hex> <step>" -> hash, from the last frame

std::string strokeKey(uint32_t cp, double step)
{
    char key[48];
    (void)std::snprintf(key, sizeof key, "%04X %.2f", cp, step);
    return key;
}

/// FNV-1a 64 over the vertices from @p first on, relative to @p origin.
std::string hashVertices(const ImDrawList *list, int32_t first, ImVec2 origin)
{
    std::uint64_t h = 14695981039346656037ULL;
    const auto mix = [&h](std::int64_t value)
    {
        for (int32_t b = 0; b < 8; ++b)
        {
            h ^= static_cast<std::uint64_t>(value >> (b * 8)) & 0xFFU;
            h *= 1099511628211ULL;
        }
    };
    for (int32_t i = first; i < list->VtxBuffer.Size; ++i)
    {
        const ImDrawVert &v = list->VtxBuffer[i];
        mix(std::llround((v.pos.x - origin.x) * 8.0f));
        mix(std::llround((v.pos.y - origin.y) * 8.0f));
        mix(static_cast<std::int64_t>(v.col));
    }
    char text[24];
    (void)std::snprintf(text, sizeof text, "%016" PRIx64, static_cast<uint64_t>(h));
    return text;
}

std::filesystem::path strokeHashFile()
{
    return std::filesystem::path(KAIWA_JTEXT_DATA_DIR) / ".." / "strokes" / "playback_hashes.txt";
}

void registerTests(ImGuiTestEngine *engine)
{
    ImGuiTest *test = nullptr;
    test = IM_REGISTER_TEST(engine, "kaiwa_ui_polish", "settings_match_oracle_and_show_inventory");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        const auto shortcuts = activeHotkeys();
        const std::array<const char *, 8> expected = {"hotkeys.does.capture",      "hotkeys.does.watch",
                                                      "hotkeys.does.hear",         "hotkeys.does.screen_text",
                                                      "hotkeys.does.dictionary",   "hotkeys.does.grammar",
                                                      "hotkeys.does.watch_tuning", "hotkeys.does.watch_screenshot"};
        IM_CHECK_EQ(shortcuts.size(), expected.size());
        for (std::size_t i = 0; i < expected.size(); ++i)
        {
            IM_CHECK_EQ(shortcuts[i].second, expected[i]);
        }
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(4);
        KaiwaUI::Tasks::post([] { glfwSetWindowSize(overlayWindow, 900, 700); });
        ctx->Yield(4);
        openSettingsTab(ctx, "tab_general");
        (void)captureHostWindow(ctx, "en", "oracle_settings_general");
        openSettingsTab(ctx, "tab_card");
        auto *content = ctx->WindowInfo("//###KaiwaLensSettings/SettingsContent").Window;
        IM_CHECK(content != nullptr);
        ctx->SetRef(content);
        const ImGuiID transliterationId =
            ImHashStr("###settings.romanization", 0, content->GetID("TransliterationFields"));
        ctx->ItemClick(transliterationId);
        ctx->Yield(3);
        ImGuiWindow *popup = nullptr;
        for (auto *window : ImGui::GetCurrentContext()->Windows)
        {
            if ((window->Flags & ImGuiWindowFlags_Popup) && window->Active)
            {
                popup = window;
                break;
            }
        }
        IM_CHECK(popup != nullptr);
        if (popup)
        {
            const float controlText =
                ctx->ItemInfo(transliterationId).RectFull.GetHeight() - ImGui::GetStyle().FramePadding.y * 2.0f;
            IM_CHECK(std::abs(popup->FontRefSize - controlText) < 0.5f);
        }
        (void)captureHostWindow(ctx, "en", "oracle_settings_transliteration");
        ctx->KeyPress(ImGuiKey_Escape);
        openSettingsTab(ctx, "tab_dictionaries");
        ctx->Yield(8);
        content = ctx->WindowInfo("//###KaiwaLensSettings/SettingsContent").Window;
        IM_CHECK(ImGui::TableFindByID(content->GetID("InstalledDictionaries")) != nullptr);
        (void)captureHostWindow(ctx, "en", "oracle_settings_inventory");
        for (const auto &[tab, picture] :
             std::array<std::pair<const char *, const char *>, 3>{{{"tab_watch", "oracle_settings_reading"},
                                                                   {"tab_recognition", "oracle_settings_recognition"},
                                                                   {"tab_help", "oracle_settings_help"}}})
        {
            openSettingsTab(ctx, tab);
            (void)captureHostWindow(ctx, "en", picture);
        }
        const auto previousTheme = kaiwaThemeMode();
        KaiwaUI::Tasks::post([] { setKaiwaTheme(KaiwaThemeMode::Dark); });
        ctx->Yield(3);
        openSettingsTab(ctx, "tab_general");
        (void)captureHostWindow(ctx, "en", "oracle_settings_dark");
        KaiwaUI::Tasks::post([previousTheme] { setKaiwaTheme(previousTheme); });
        ctx->Yield(3);
        KaiwaUI::Tasks::post([] { glfwSetWindowSize(overlayWindow, 660, 480); });
        ctx->Yield(4);
        openSettingsTab(ctx, "tab_general");
        (void)captureHostWindow(ctx, "en", "oracle_settings_narrow");
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };
    test = IM_REGISTER_TEST(engine, "kaiwa_ui_polish", "grammar_fills_resized_host_and_aligns_results");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        kaiwaCurrentMode.store(KaiwaMode::GrammarAnalysis, std::memory_order_relaxed);
        ctx->Yield(6);
        KaiwaUI::Tasks::post([] { glfwSetWindowSize(overlayWindow, 1200, 700); });
        ctx->Yield(4);
        auto *root = ctx->WindowInfo("//###KaiwaLensGrammar").Window;
        IM_CHECK(root != nullptr);
        IM_CHECK(std::abs(root->Size.x - ImGui::GetIO().DisplaySize.x) < 1.0f);
        IM_CHECK(std::abs(root->Size.y - ImGui::GetIO().DisplaySize.y) < 1.0f);
        ctx->SetRef(root);
        ctx->ItemInputValue("**/##grammarInput", "\xe6\x9d\xa5\xe3\x81\x9f");
        ctx->ItemClick("**/###grammar.analyze");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (ctx->ItemInfo("**/##grammar.field.dictionary_form", ImGuiTestOpFlags_NoError).ID == 0 &&
               std::chrono::steady_clock::now() < deadline)
        {
            ctx->Yield();
        }
        IM_CHECK(ctx->ItemInfo("**/##grammar.field.dictionary_form", ImGuiTestOpFlags_NoError).ID != 0);
        const auto dictionaryField = ctx->ItemInfo("**/##grammar.field.dictionary_form");
        const auto tenseField = ctx->ItemInfo("**/##grammar.field.tense");
        IM_CHECK(std::abs(dictionaryField.RectFull.Min.x - tenseField.RectFull.Min.x) < 0.5f);
        (void)captureHostWindow(ctx, "en", "oracle_grammar_resized");
        ctx->ItemClick("**/###grammar.tab.table");
        ctx->Yield(3);
        (void)captureHostWindow(ctx, "en", "oracle_grammar_table");
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    /* ── The greeting: the tour, and what's new ──────────────────────
     *
     * Both screens are shown once, on a machine nobody is watching, and
     * then never again. That is the worst possible place for a bug: a
     * panel that draws nothing looks exactly like a panel that correctly
     * decided not to appear. Whether it SHOULD appear is arithmetic and is
     * asserted in cpp_tests; this is whether it draws when asked.
     *
     * The greeting records which version it greeted, in the real settings
     * file, so these tests put that key back the way they found it.
     */

    /* ── The tour on a pretend screen (spec 031) ─────────────────────
     *
     * Every step done here the way a learner does it: the learner's own
     * shortcut pressed, a box dragged over the pretend page, the pointer
     * moved onto a pretend popup. Nothing is captured, looked up or
     * registered; the record and the progress are what is checked.
     *
     * The tests save and restore tour.reading; the host never saves the
     * settings file. The record is appended to the real tour_record.txt, as
     * the live tour's test did, and read back from its end.
     */
    static const auto tourRecordTail = [](std::size_t lines)
    {
        const auto path = std::filesystem::path(Settings::getUserDatabasePath()).parent_path() / "tour_record.txt";
        std::ifstream in(path, std::ios::binary);
        std::vector<std::string> all;
        for (std::string line; std::getline(in, line);)
        {
            all.push_back(line);
        }
        if (all.size() > lines)
        {
            all.erase(all.begin(), all.end() - static_cast<std::ptrdiff_t>(lines));
        }
        return all;
    };
    static const auto recordSays = [](const std::string &line, const std::string &step, const std::string &outcome)
    {
        const auto record = Tour::parseRecord(line);
        return record && record->step == step && Tour::outcomeName(record->outcome) == outcome;
    };
    static const auto pressCapture = [](ImGuiTestContext *ctx)
    {
        const ImGuiKeyChord chord =
            Tour::chordOf(Settings::SettingsManager::get().getString("hotkeys.capture", "Ctrl+Alt+X"),
                          ImGui::GetIO().ConfigMacOSXBehaviors);
        ctx->KeyPress(chord);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "lens_describes_a_line");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // Spec 068 T015 / SC-002: what Lens Mode draws over a line comes from
        // the strip's words and readings, the card's part of speech and the Lua
        // grammar catalogue. On the Local lane, where it runs in the app.
        // 日本語を勉強しなければならない: 日本語 (0-3) を (3) 勉強 (4-6) ...
        const std::string text = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x82\x92\xE5\x8B\x89\xE5\xBC\xB7\xE3\x81\x97"
                                 "\xE3\x81\xAA\xE3\x81\x91\xE3\x82\x8C\xE3\x81\xB0\xE3\x81\xAA\xE3\x82\x89\xE3\x81\xAA"
                                 "\xE3\x81\x84";
        auto done = std::make_shared<std::atomic<bool>>(false);
        auto line = std::make_shared<Kaiwa::ScreenText::AnnotatedLine>();
        KaiwaUI::Tasks::run(
            [text, done, line]
            {
                *line = Kaiwa::ScreenText::annotate(1, text, KaiwaUI::FamiliarityRule{}, {});
                done->store(true);
            });
        const auto start = std::chrono::steady_clock::now();
        while (!done->load() && std::chrono::steady_clock::now() - start < std::chrono::seconds(30))
        {
            ctx->Yield();
        }
        IM_CHECK(done->load());
        IM_CHECK(!line->words.empty());

        const auto readingOf = [&](std::size_t begin, std::size_t end)
        {
            std::string r;
            for (const auto &w : line->words)
            {
                for (const auto &run : w.ruby)
                {
                    if (run.beginCp >= begin && run.endCp <= end)
                    {
                        r += run.reading;
                    }
                }
            }
            return r;
        };
        // 日本語 is read にほんご, 勉強 べんきょう (FR-008).
        IM_CHECK_STR_EQ(readingOf(0, 3).c_str(), "\xE3\x81\xAB\xE3\x81\xBB\xE3\x82\x93\xE3\x81\x94");
        IM_CHECK_STR_EQ(readingOf(4, 6).c_str(), "\xE3\x81\xB9\xE3\x82\x93\xE3\x81\x8D\xE3\x82\x87\xE3\x81\x86");
        // A word with no kanji carries no reading; every reading lies inside its word.
        bool benkyouHasPos = false;
        for (const auto &w : line->words)
        {
            for (const auto &run : w.ruby)
            {
                IM_CHECK(run.beginCp >= w.beginCp && run.endCp <= w.endCp);
            }
            if (w.beginCp == 3 && w.endCp == 4)
            {
                IM_CHECK(w.ruby.empty()); // を
            }
            if (w.beginCp == 4)
            {
                benkyouHasPos = !w.partOfSpeech.empty(); // the card's class for 勉強 (FR-012)
            }
        }
        IM_CHECK(benkyouHasPos);
        // The catalogue's obligation pattern, by its id (FR-012, AGENTS.md).
        bool obligation = false;
        for (const auto &p : line->patterns)
        {
            obligation = obligation || p.id == "obligation";
        }
        IM_CHECK(obligation);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "lens_layers");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // Spec 068 T036, FR-014: the layers are the learner's choice, kept in
        // the settings, changed from Settings and offered in the tray.
        auto &settings = Settings::SettingsManager::get();
        const bool furigana = settings.getBool("ocr.screen_text.lens.furigana", true);
        const bool grammar = settings.getBool("ocr.screen_text.lens.grammar", false);

        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(4);
        openSettingsTab(ctx, "tab_hotkeys");
        ctx->ItemClick("**/###screen_text.lens.furigana");
        ctx->Yield(2);
        IM_CHECK(settings.getBool("ocr.screen_text.lens.furigana", true) == !furigana);
        ctx->ItemClick("**/###screen_text.lens.grammar");
        ctx->Yield(2);
        IM_CHECK(settings.getBool("ocr.screen_text.lens.grammar", false) == !grammar);

        // The tray's submenu says the same, item by item.
        bool found = false;
        for (const auto &item : KaiwaTray::buildMenu().items)
        {
            if (item.submenu.size() != 5)
            {
                continue;
            }
            found = true;
            IM_CHECK(item.submenu[0].checkable && item.submenu[0].checked == !furigana);
            IM_CHECK(item.submenu[3].checkable && item.submenu[3].checked == !grammar);
        }
        IM_CHECK(found);

        // Back as they were.
        ctx->ItemClick("**/###screen_text.lens.furigana");
        ctx->ItemClick("**/###screen_text.lens.grammar");
        ctx->Yield(2);
        IM_CHECK(settings.getBool("ocr.screen_text.lens.furigana", true) == furigana);
        IM_CHECK(settings.getBool("ocr.screen_text.lens.grammar", false) == grammar);
        restHost();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "lens_annotation_time");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // Spec 068 T006 (research T-R5): how long describing a line takes, over
        // every line of the OCR corpus's expected texts, on the Local lane as
        // in the app. A measurement: printed, with a loose bound only.
        const std::filesystem::path corpus = std::filesystem::path(KAIWA_JTEXT_DATA_DIR).parent_path() / "ocr";
        std::vector<std::string> lines;
        std::error_code ec;
        for (const auto &dir : std::filesystem::directory_iterator(corpus, ec))
        {
            std::ifstream in(dir.path() / "expected.txt");
            std::string line;
            while (std::getline(in, line))
            {
                if (!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                if (!line.empty())
                {
                    lines.push_back(line);
                }
            }
        }
        IM_CHECK(!lines.empty());
        auto done = std::make_shared<std::atomic<bool>>(false);
        auto times = std::make_shared<std::vector<double>>();
        KaiwaUI::Tasks::run(
            [lines, done, times]
            {
                (void)Kaiwa::ScreenText::annotate(0, lines.front(), KaiwaUI::FamiliarityRule{}, {}); // warm
                for (const std::string &line : lines)
                {
                    const auto t0 = std::chrono::steady_clock::now();
                    (void)Kaiwa::ScreenText::annotate(1, line, KaiwaUI::FamiliarityRule{}, {});
                    times->push_back(
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
                }
                done->store(true);
            });
        const auto start = std::chrono::steady_clock::now();
        while (!done->load() && std::chrono::steady_clock::now() - start < std::chrono::seconds(120))
        {
            ctx->Yield();
        }
        IM_CHECK(done->load());
        std::vector<double> sorted = *times;
        std::sort(sorted.begin(), sorted.end());
        double sum = 0.0;
        for (const double t : sorted)
        {
            sum += t;
        }
        const double mean = sum / static_cast<double>(sorted.size());
        const double median = sorted[sorted.size() / 2];
        const double p95 = sorted[std::min(sorted.size() - 1, sorted.size() * 95 / 100)];
        std::printf("[lens] annotation time over %zu corpus lines: median %.1f ms, mean %.1f ms, p95 %.1f ms, "
                    "max %.1f ms; a 40-line page at the mean: %.0f ms\n",
                    sorted.size(), median, mean, p95, sorted.back(), mean * 40.0);
        IM_CHECK(median < 100.0);
    };

    // ── Auto Text Tracking itself (spec 067 T064) ─────────────────────────
    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "the_held_key_opens_the_card_of_a_word_read");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // US1 scenario 1, FR-009(b): the key held on a word already read opens
        // its card, with no read in between.
        ScreenTextFixture fixture;
        ScreenTextFixture::start();
        auto &session = Kaiwa::ScreenText::Session::get();
        IM_CHECK(session.state() == Kaiwa::ScreenText::SessionState::Reading);

        // The pointer resting on the line with the key up: nothing.
        session.setTestInput(Kaiwa::ScreenText::Point{110, 115}, false);
        ctx->SleepNoSkip(0.5f, 0.05f);
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle);

        // The key down over 日: its card.
        session.setTestInput(Kaiwa::ScreenText::Point{110, 115}, true);
        IM_CHECK(waitWallClock(ctx, 3.0f,
                               [] { return kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup; }));
        // And no "Recognizing": the answer came from what was read.
        IM_CHECK(CaptureToast::snapshot().text != KaiwaUI::Text::tr("capture.status.recognizing"));
        session.setTestInput(std::nullopt, false);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        restHost();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "the_key_over_text_not_read_says_so_and_gives_up");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // FR-010 (T069): the key on a place with no line read yet asks for a
        // read there and says "Recognizing" while it waits, as a capture
        // does; with no recogniser on this screen no read lands, and the
        // words go away once the wait is given up, not left on screen.
        ScreenTextFixture fixture;
        ScreenTextFixture::start();
        auto &session = Kaiwa::ScreenText::Session::get();
        const std::string recognizing = KaiwaUI::Text::tr("capture.status.recognizing");
        session.setTestInput(Kaiwa::ScreenText::Point{700, 500}, true);
        IM_CHECK(waitWallClock(ctx, 2.0f, [&] { return CaptureToast::snapshot().text == recognizing; }));
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle);
        IM_CHECK(waitWallClock(ctx, 5.0f, [&] { return !CaptureToast::visible(); }));
        session.setTestInput(std::nullopt, false);
        restHost();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "a_capture_over_text_read_needs_no_read");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // FR-009(a), D3: a capture over lines read is answered from them, the
        // line in the capture's own coordinates as a recogniser gives it; one
        // that reaches off the monitor read is not.
        ScreenTextFixture fixture;
        ScreenTextFixture::start();
        auto &session = Kaiwa::ScreenText::Session::get();
        const auto known = session.answerCapture({80, 90, 400, 60});
        IM_CHECK(known.has_value());
        if (known)
        {
            IM_CHECK_EQ(known->items.size(), 1u);
            IM_CHECK(known->items[0].text == ScreenTextFixture::line().text);
            IM_CHECK(!known->items[0].polygon.empty() && known->items[0].polygon[0].x == 20.0f);
        }
        IM_CHECK(!session.answerCapture({1200, 700, 200, 200}).has_value()); // off the monitor read

#ifdef KAIWA_HAS_PADDLEOCR
        if (!known)
        {
            return;
        }
        // Shown as a capture's word boxes are, with no "Recognizing" first.
        // Only where the host has the capture path (KAIWA_HAS_PADDLEOCR).
        KaiwaUI::Popups::setHeadless(true);
        submitCachedCapture(std::move(*known), 80, 90, 400, 60);
        ctx->Yield(4);
        IM_CHECK(KaiwaUI::Popups::any());
        IM_CHECK(CaptureToast::snapshot().text != KaiwaUI::Text::tr("capture.status.recognizing"));
        KaiwaUI::Popups::clear();
        KaiwaUI::Popups::setHeadless(false);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
#else
        (void)ctx;
#endif
        restHost();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "the_badge_and_the_tray_say_it_is_on");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // FR-013: the learner can see the mode reads - the badge and the tray's
        // check - and FR-015: nothing shows it reading while the session is
        // locked, as nothing is read.
        const auto trayChecked = []
        {
            const std::string label = KaiwaUI::Text::tr("tray.screen_text");
            for (const auto &item : KaiwaTray::buildMenu().items)
            {
                if (item.label == label)
                {
                    return std::optional<bool>(item.checkable && item.checked);
                }
            }
            return std::optional<bool>();
        };
        ScreenTextFixture fixture;
        auto &session = Kaiwa::ScreenText::Session::get();
        Kaiwa::ScreenText::Badge::update();
        IM_CHECK(!Kaiwa::ScreenText::Badge::shown());
        IM_CHECK(trayChecked() == std::optional<bool>(false));

        ScreenTextFixture::start();
        Kaiwa::ScreenText::Badge::update();
        ctx->Yield(2);
        IM_CHECK(Kaiwa::ScreenText::Badge::shown());
        IM_CHECK(trayChecked() == std::optional<bool>(true));

        session.onLock(true);
        IM_CHECK(session.state() == Kaiwa::ScreenText::SessionState::Paused);
        Kaiwa::ScreenText::Badge::update();
        IM_CHECK(!Kaiwa::ScreenText::Badge::shown());
        session.onLock(false);
        Kaiwa::ScreenText::Badge::update();
        IM_CHECK(Kaiwa::ScreenText::Badge::shown());

        session.stop();
        Kaiwa::ScreenText::Badge::update();
        ctx->Yield(2);
        IM_CHECK(!Kaiwa::ScreenText::Badge::shown());
        IM_CHECK(trayChecked() == std::optional<bool>(false));
        restHost();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "a_word_in_watchs_band_answers_from_watch");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // FR-021 (T066): with Watch on, its band is Watch's. The held key on
        // Watch's subtitle opens that word's card; on the band where Watch
        // shows nothing it asks for no read and says no "Recognizing".
        ScreenTextFixture fixture;
        ScreenTextFixture::start();
        auto &session = Kaiwa::ScreenText::Session::get();
        Kaiwa::ScreenText::CacheLine subtitle;
        subtitle.bounds = {200, 650, 240, 40};
        subtitle.text = "\xE5\x8B\x89\xE5\xBC\xB7"; // 勉強
        session.setWatchBand(Kaiwa::ScreenText::Rect{0, 600, 1280, 200}, {subtitle});

        const std::string recognizing = KaiwaUI::Text::tr("capture.status.recognizing");
        session.setTestInput(Kaiwa::ScreenText::Point{900, 700}, true); // the band, no subtitle there
        ctx->SleepNoSkip(0.5f, 0.05f);
        std::this_thread::sleep_for(std::chrono::milliseconds(400)); // past the key's rest, in wall time
        ctx->Yield(3);
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle);
        IM_CHECK(CaptureToast::snapshot().text != recognizing);

        session.setTestInput(Kaiwa::ScreenText::Point{210, 670}, true); // on 勉
        IM_CHECK(waitWallClock(ctx, 3.0f,
                               [] { return kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup; }));
        session.setTestInput(std::nullopt, false);
        session.setWatchBand(std::nullopt, {});
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        restHost();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "open_word_boxes_follow_what_is_read");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // FR-022 (T067): what an open capture shows follows the screen. Text
        // the screen changed under is left out until it is read again, and
        // what is read then is what the boxes show; a capture of Watch's band
        // is not followed by the cache. (The rebuild of the boxes themselves
        // needs the capture path: KAIWA_HAS_PADDLEOCR.)
        ScreenTextFixture fixture;
        ScreenTextFixture::start();
        auto &session = Kaiwa::ScreenText::Session::get();
        const Kaiwa::ScreenText::Rect area{80, 90, 400, 60};
        auto shown = session.followCapture(area);
        IM_CHECK(shown.has_value() && shown->items.size() == 1u);
        const uint64_t before = session.generation();

        // The page changes under the line: it is not shown, and the change is seen.
        session.withCore([](Kaiwa::ScreenText::SessionCore &core)
                         { return core.cache().markStale({100, 100, 300, 30}); });
        IM_CHECK(session.generation() != before);
        shown = session.followCapture(area);
        IM_CHECK(shown.has_value() && shown->items.empty());

        // Read again with new text: that is what shows.
        Kaiwa::ScreenText::CacheLine again = ScreenTextFixture::line();
        again.text = "\xE6\x9B\xB8\xE3\x81\x8F"; // 書く
        session.withCore(
            [&](Kaiwa::ScreenText::SessionCore &core)
            {
                core.cache().replace({100, 100, 300, 30}, {again});
                return 0;
            });
        shown = session.followCapture(area);
        IM_CHECK(shown.has_value() && shown->items.size() == 1u);
        if (shown && !shown->items.empty())
        {
            IM_CHECK(shown->items[0].text == again.text);
        }

        session.setWatchBand(Kaiwa::ScreenText::Rect{0, 80, 1280, 100}, {});
        IM_CHECK(!session.followCapture(area).has_value());
        session.setWatchBand(std::nullopt, {});
        (void)ctx;
        restHost();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "the_badge_says_when_the_pointers_screen_is_not_shared");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // T045, contracts/interface.md: on Wayland only the shared monitors are
        // read. The pointer on another one: the badge says that screen is not
        // shared and what to do; back on the shared one, the mode's name again.
        ScreenTextFixture fixture;
        ScreenTextFixture::start();
        auto &session = Kaiwa::ScreenText::Session::get();
        session.setTestShared({ScreenTextFixture::kMonitor});
        const std::string name = KaiwaUI::Text::tr("screen_text.name");
        const std::string notShared = KaiwaUI::Text::fill("screen_text.not_shared", {{"mode", name}});

        session.setTestInput(Kaiwa::ScreenText::Point{3000, 300}, false); // off the shared monitor
        IM_CHECK(waitWallClock(ctx, 2.0f, [&] { return session.notShared(); }));
        Kaiwa::ScreenText::Badge::update();
        IM_CHECK(Kaiwa::ScreenText::Badge::shownText() == notShared);

        session.setTestInput(Kaiwa::ScreenText::Point{300, 300}, false); // back on it
        IM_CHECK(waitWallClock(ctx, 2.0f, [&] { return !session.notShared(); }));
        Kaiwa::ScreenText::Badge::update();
        IM_CHECK(Kaiwa::ScreenText::Badge::shownText() == name);
        session.setTestInput(std::nullopt, false);
        restHost();
    };
    test = IM_REGISTER_TEST(engine, "kaiwa_screen_text", "turning_it_off_forgets_everything");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // FR-014, SC-007: off, nothing read before can be looked up or captured
        // from, and the held key does nothing.
        ScreenTextFixture fixture;
        ScreenTextFixture::start();
        auto &session = Kaiwa::ScreenText::Session::get();
        IM_CHECK(!session.currentLines().empty());
        session.stop();
        IM_CHECK(session.currentLines().empty());
        IM_CHECK(session.withCore([](Kaiwa::ScreenText::SessionCore &core) { return core.cache().size(); }) == 0u);
        IM_CHECK(!session.answerCapture({80, 90, 400, 60}).has_value());
        session.setTestInput(Kaiwa::ScreenText::Point{110, 115}, true);
        session.lookupAt({110, 115});
        ctx->SleepNoSkip(0.5f, 0.05f);
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle);
        session.setTestInput(std::nullopt, false);
        restHost();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "the_tour_window_opens_and_leaves");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string saved = settings.getString("tour.reading", "not_started");
        settings.setString("tour.reading", "not_started");

        Tour::Window::start(Tour::ChapterId::Reading);
        ctx->Yield(4);
        IM_CHECK(Tour::Window::open());
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Tour);
        Tour::Window::Snapshot shot = Tour::Window::snapshot();
        IM_CHECK(shot.canvasShown);
        IM_CHECK(shot.step == "reading.welcome");
        IM_CHECK(shot.stepCount == 6);
        // SC-004: open within a second of being asked.
        IM_CHECK(shot.openedMs.has_value() && *shot.openedMs < 1000.0);
        IM_CHECK(ctx->ItemInfo("**/##tour_canvas", ImGuiTestOpFlags_NoError).ID != 0);
        IM_CHECK(ctx->ItemInfo("**/###tour.window.leave", ImGuiTestOpFlags_NoError).ID != 0);

        // The language and the theme change under it: it follows at once.
        const std::string before(KaiwaUI::Text::currentCode());
        const std::string other = before == "ru" ? "en" : "ru";
        IM_CHECK_NO_RET(KaiwaUI::Text::setLanguage(other));
        ctx->Yield(2);
        const std::string next = ctx->ItemInfo("**/###tour.window.next").DebugLabel;
        IM_CHECK(next.rfind(KaiwaUI::Text::tr("tour.window.next"), 0) == 0);
        KaiwaUI::Text::setLanguage(before);
        const KaiwaThemeMode theme = kaiwaThemeMode();
        kaiwaSetPalette(theme == KaiwaThemeMode::Dark ? KaiwaThemeMode::Light : KaiwaThemeMode::Dark);
        ctx->Yield(2);
        IM_CHECK(Tour::Window::snapshot().canvasShown);
        kaiwaSetPalette(theme);
        ctx->Yield(1);

        // Escape leaves, the place kept.
        ctx->KeyPress(ImGuiKey_Escape);
        ctx->Yield(2);
        IM_CHECK(!Tour::Window::open());
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle);
        IM_CHECK(settings.getString("tour.reading", "") == "in_progress:0");

        settings.setString("tour.reading", saved);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "the_reading_chapter_is_done_by_the_learner");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string saved = settings.getString("tour.reading", "not_started");
        const std::string savedCapture = settings.getString("hotkeys.capture", "Ctrl+Alt+X");
        settings.setString("tour.reading", "not_started");

        Tour::Window::start(Tour::ChapterId::Reading);
        ctx->Yield(4);
        g_captureName = "tour_reading_welcome"; // for a person to look at
        ctx->Yield(2);
        ctx->ItemClick("**/###tour.window.next");
        ctx->Yield(2);
        IM_CHECK(Tour::Window::snapshot().step == "reading.shortcut");
        ctx->SleepNoSkip(1.2f, 0.1f);                 // the demonstration holds the shortcut
        g_captureName = "tour_reading_shortcut_demo"; // for a person to look at
        ctx->Yield(2);

        // A rebinding before the step is acted on: the step checks the new one.
        settings.setString("hotkeys.capture", "Ctrl+Shift+J");
        ctx->Yield(1);
        pressCapture(ctx);
        ctx->Yield(2);
        Tour::Window::Snapshot shot = Tour::Window::snapshot();
        IM_CHECK(shot.step == "reading.draw");
        IM_CHECK(shot.captureArmed);
        settings.setString("hotkeys.capture", savedCapture);
        g_captureName = "tour_reading_draw"; // for a person to look at
        ctx->Yield(2);

        // A box over the pretend page's first line.
        ctx->Yield(2);
        shot = Tour::Window::snapshot();
        ctx->MouseMoveToPos(ImVec2(shot.lineMinX - 20.0f, shot.lineMinY - 14.0f));
        ctx->MouseDown(ImGuiMouseButton_Left);
        ctx->MouseMoveToPos(ImVec2(shot.lineMaxX + 20.0f, shot.lineMaxY + 14.0f));
        ctx->MouseUp(ImGuiMouseButton_Left);
        ctx->Yield(2);
        shot = Tour::Window::snapshot();
        IM_CHECK(shot.step == "reading.words");
        IM_CHECK(shot.popupsShown);
        g_captureName = "tour_reading_words"; // for a person to look at
        ctx->Yield(2);

        // Onto a word of the popup: its card opens.
        ctx->MouseMoveToPos(ImVec2(shot.wordX - 4.0f, shot.wordY));
        ctx->MouseMoveToPos(ImVec2(shot.wordX, shot.wordY));
        ctx->Yield(3);
        shot = Tour::Window::snapshot();
        IM_CHECK(shot.step == "reading.card");
        IM_CHECK(shot.cardOpen);
        g_captureName = "tour_reading_card"; // for a person to look at
        ctx->Yield(2);

        ctx->ItemClick("**/###tour.window.next");
        ctx->Yield(2);
        IM_CHECK(Tour::Window::snapshot().step == "reading.done");
        ctx->ItemClick("**/###tour.window.next");
        ctx->Yield(2);
        IM_CHECK(!Tour::Window::open());
        IM_CHECK(settings.getString("tour.reading", "") == "done");

        // One line per step, each saying what the learner did there.
        const auto lines = tourRecordTail(6);
        IM_CHECK(lines.size() == 6);
        if (lines.size() == 6)
        {
            IM_CHECK(recordSays(lines[0], "reading.welcome", "completed_next"));
            IM_CHECK(recordSays(lines[1], "reading.shortcut", "completed"));
            IM_CHECK(recordSays(lines[2], "reading.draw", "completed"));
            IM_CHECK(recordSays(lines[3], "reading.words", "completed"));
            IM_CHECK(recordSays(lines[4], "reading.card", "completed_next"));
            IM_CHECK(recordSays(lines[5], "reading.done", "completed_next"));
        }

        settings.setString("tour.reading", saved);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "the_card_chapter_is_done_by_the_learner");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string saved = settings.getString("tour.card", "not_started");
        settings.setString("tour.card", "not_started");
        const auto pointAt = [ctx](const char *part)
        {
            const auto parts = Tour::Window::snapshot().parts;
            const auto it = parts.find(part);
            IM_CHECK_RETV(it != parts.end(), false);
            ctx->MouseMoveToPos(ImVec2(it->second.first - 3.0f, it->second.second));
            ctx->MouseMoveToPos(ImVec2(it->second.first, it->second.second));
            return true;
        };

        Tour::Window::start(Tour::ChapterId::Card);
        ctx->Yield(4);
        IM_CHECK(Tour::Window::snapshot().step == "card.meanings");
        IM_CHECK(Tour::Window::snapshot().cardOpen);
        g_captureName = "tour_card_meanings";
        ctx->Yield(2);
        ctx->ItemClick("**/###tour.window.next");
        ctx->Yield(3);

        // The pitch line: pointing at it explains it.
        IM_CHECK(Tour::Window::snapshot().step == "card.pitch");
        pointAt("pitch");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "card.kanji");

        // The kanji page, then a stroke diagram, enlarged.
        ctx->ItemClick("**/###card.tab.kanji");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "card.strokes");
        IM_CHECK(Tour::Window::snapshot().cardPage == 1);
        ctx->SleepNoSkip(2.2f, 0.1f);        // the demonstration enlarges the first diagram
        g_captureName = "tour_card_strokes"; // the stroke drawings, for the owner to look at (T005)
        ctx->Yield(2);
        pointAt("strokes.0");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "card.examples");

        ctx->ItemClick("**/###card.tab.examples");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "card.hear");
        IM_CHECK(Tour::Window::snapshot().cardPage == 0); // the hear step starts on the word page

        // Hear it: no sound (FR-002); the button says it speaks.
        ctx->ItemClick("**/###card.hear_it");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "card.size");
        ctx->ItemClick("**/###tour.window.next");
        ctx->Yield(2);
        IM_CHECK(!Tour::Window::open());
        IM_CHECK(settings.getString("tour.card", "") == "done");

        settings.setString("tour.card", saved);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "the_watch_chapter_is_done_by_the_learner");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string saved = settings.getString("tour.watch", "not_started");
        settings.setString("tour.watch", "not_started");

        Tour::Window::start(Tour::ChapterId::Watch);
        ctx->Yield(4);
        IM_CHECK(Tour::Window::snapshot().step == "watch.shortcut");
        const ImGuiKeyChord watch =
            Tour::chordOf(settings.getString("hotkeys.watch", "Ctrl+Alt+W"), ImGui::GetIO().ConfigMacOSXBehaviors);
        ctx->KeyPress(watch);
        ctx->Yield(3);
        Tour::Window::Snapshot shot = Tour::Window::snapshot();
        IM_CHECK(shot.step == "watch.box");

        // A box over the pretend video's subtitle: the reading line starts.
        ctx->MouseMoveToPos(ImVec2(shot.lineMinX - 16.0f, shot.lineMinY - 12.0f));
        ctx->MouseDown(ImGuiMouseButton_Left);
        ctx->MouseMoveToPos(ImVec2(shot.lineMaxX + 16.0f, shot.lineMaxY + 12.0f));
        ctx->MouseUp(ImGuiMouseButton_Left);
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "watch.follows");
        g_captureName = "tour_watch_follows";
        ctx->Yield(2);

        // Two subtitles later the line has followed them, and the step is done.
        ctx->SleepNoSkip(9.0f, 0.1f);
        shot = Tour::Window::snapshot();
        IM_CHECK(shot.step == "watch.point");

        // A word on the line: its pretend card.
        const auto strip = shot.parts.find("strip");
        IM_CHECK(strip != shot.parts.end());
        if (strip != shot.parts.end())
        {
            const auto parts = Tour::Window::snapshot().parts;
            ctx->MouseMoveToPos(ImVec2(strip->second.first, strip->second.second));
            ctx->Yield(2);
            // The line's first word, at its left.
            for (float dx = -200.0f; dx <= 200.0f && Tour::Window::open(); dx += 25.0f)
            {
                ctx->MouseMoveToPos(ImVec2(strip->second.first + dx, strip->second.second - 6.0f));
                ctx->Yield(1);
            }
        }
        ctx->Yield(2);
        IM_CHECK(!Tour::Window::open());
        IM_CHECK(settings.getString("tour.watch", "") == "done");

        settings.setString("tour.watch", saved);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "the_everything_chapter_is_done_by_the_learner");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string saved = settings.getString("tour.everything", "not_started");
        const std::string savedTheme = settings.getString("ui.theme", "");
        const KaiwaThemeMode theme = kaiwaThemeMode();
        settings.setString("tour.everything", "not_started");

        Tour::Window::start(Tour::ChapterId::Everything);
        ctx->Yield(4);
        Tour::Window::Snapshot shot = Tour::Window::snapshot();
        IM_CHECK(shot.step == "everything.tray");
        g_captureName = "tour_everything_tray";
        ctx->Yield(2);
        ctx->ItemClick("**/##tour_tray_icon");
        ctx->Yield(3);

        // The pretend search finds what the mock knows.
        IM_CHECK(Tour::Window::snapshot().step == "everything.search");
        ctx->ItemInput("**/##tour_search_field");
        ctx->KeyCharsAppend("yomu");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "everything.settings");

        ctx->ItemClick("**/###tray.settings");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "everything.theme");

        // The pretend theme: only the picture changes (US4 scenario 3).
        ctx->ItemClick(theme == KaiwaThemeMode::Dark ? "**/###settings.theme.light" : "**/###settings.theme.dark");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "everything.shortcuts");
        IM_CHECK(kaiwaThemeMode() == theme);
        IM_CHECK(settings.getString("ui.theme", "") == savedTheme);
        g_captureName = "tour_everything_settings";
        ctx->Yield(2);

        ctx->ItemClick("**/###tour.window.next");
        ctx->Yield(2);
        IM_CHECK(!Tour::Window::open());
        IM_CHECK(settings.getString("tour.everything", "") == "done");
        IM_CHECK(kaiwaThemeMode() == theme);

        settings.setString("tour.everything", saved);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "leaving_and_coming_back");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string savedReading = settings.getString("tour.reading", "not_started");
        const std::string savedCard = settings.getString("tour.card", "not_started");
        settings.setString("tour.reading", "done");
        settings.setString("tour.card", "not_started");

        // Into the card chapter, a step in, then leave.
        Tour::Window::start(Tour::ChapterId::Card);
        ctx->Yield(3);
        ctx->ItemClick("**/###tour.window.next");
        ctx->Yield(2);
        ctx->ItemClick("**/###tour.window.leave");
        ctx->Yield(2);
        IM_CHECK(!Tour::Window::open());
        IM_CHECK(settings.getString("tour.card", "") == "in_progress:1");

        // Show me around (the notification area's and Settings' own call):
        // back where the learner was, with the offer to start over.
        Tour::Window::startWhereLeft();
        ctx->Yield(3);
        Tour::Window::Snapshot shot = Tour::Window::snapshot();
        IM_CHECK(shot.step == "card.pitch");
        IM_CHECK(shot.resumed);
        IM_CHECK(ctx->ItemInfo("**/###tour.window.start_over", ImGuiTestOpFlags_NoError).ID != 0);
        ctx->ItemClick("**/###tour.window.start_over");
        ctx->Yield(2);
        shot = Tour::Window::snapshot();
        IM_CHECK(shot.step == "card.meanings");
        IM_CHECK(!shot.resumed);
        ctx->ItemClick("**/###tour.window.leave");
        ctx->Yield(2);

        // Settings lists the chapters with their states, each one a button away.
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(3);
        openSettingsTab(ctx, "tab_help");
        ctx->ItemOpen("**/###settings.getting_started");
        ctx->Yield(2);
        // (The rows below the fold are not on screen to be found; the first
        // one stands for them.)
        IM_CHECK(ctx->ItemInfo("**/reading/###settings.tour.open", ImGuiTestOpFlags_NoError).ID != 0);
        ctx->ItemClick("**/reading/###settings.tour.open");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::open());
        IM_CHECK(Tour::Window::snapshot().step == "reading.welcome"); // a finished chapter replays
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Tour);
        Tour::Window::leave();
        ctx->Yield(2);

        settings.setString("tour.reading", savedReading);
        settings.setString("tour.card", savedCard);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "a_step_can_be_interrupted_replayed_skipped_and_left");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string saved = settings.getString("tour.reading", "not_started");
        settings.setString("tour.reading", "not_started");

        Tour::Window::start(Tour::ChapterId::Reading);
        ctx->Yield(4);
        ctx->ItemClick("**/###tour.window.next");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().demoPlaying);
        ctx->ItemClick("**/###tour.window.show_again");
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().demoPlaying);
        pressCapture(ctx); // during the demonstration: it stops, and counts
        ctx->Yield(2);
        IM_CHECK(Tour::Window::snapshot().step == "reading.draw");
        ctx->ItemClick("**/###tour.window.skip");
        ctx->Yield(2);
        IM_CHECK(Tour::Window::snapshot().step == "reading.words");
        ctx->ItemClick("**/###tour.window.leave");
        ctx->Yield(2);
        IM_CHECK(!Tour::Window::open());
        IM_CHECK(settings.getString("tour.reading", "") == "in_progress:3");

        const auto lines = tourRecordTail(3);
        IM_CHECK(lines.size() == 3);
        if (lines.size() == 3)
        {
            const auto shortcut = Tour::parseRecord(lines[0]);
            IM_CHECK(shortcut && shortcut->step == "reading.shortcut");
            IM_CHECK(shortcut && shortcut->demo == Tour::DemoSeen::Interrupted);
            IM_CHECK(shortcut && shortcut->replays == 1);
            const auto draw = Tour::parseRecord(lines[1]);
            IM_CHECK(draw && draw->outcome == Tour::Outcome::Skipped);
            const auto words = Tour::parseRecord(lines[2]);
            IM_CHECK(words && words->outcome == Tour::Outcome::Left);
        }

        settings.setString("tour.reading", saved);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "a_global_shortcut_acts_on_the_tour");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string saved = settings.getString("tour.reading", "not_started");
        settings.setString("tour.reading", "in_progress:1");
        Tour::Window::start(Tour::ChapterId::Reading);
        ctx->Yield(3);
        IM_CHECK(Tour::Window::snapshot().step == "reading.shortcut");
        // As the system delivers it, through the one dispatch (FR-011).
        onHotkeyPressed(HOTKEY_CAPTURE_SCREEN);
        ctx->Yield(2);
        IM_CHECK(Tour::Window::snapshot().step == "reading.draw");
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Tour); // no real capture behind it
        Tour::Window::leave();
        ctx->Yield(2);
        settings.setString("tour.reading", saved);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_tour", "opening_settings_leaves_the_tour");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string saved = settings.getString("tour.reading", "not_started");
        settings.setString("tour.reading", "in_progress:1");
        Tour::Window::start(Tour::ChapterId::Reading);
        ctx->Yield(3);
        // A second start brings it forward and keeps it.
        Tour::Window::bringForward();
        ctx->Yield(1);
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Tour);
        // The tray's Settings, while the tour is open (FR-024).
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(3);
        IM_CHECK(!Tour::Window::open());
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Settings);
        IM_CHECK(settings.getString("tour.reading", "") == "in_progress:1");
        const auto lines = tourRecordTail(1);
        const auto left = lines.empty() ? std::nullopt : Tour::parseRecord(lines.back());
        IM_CHECK(left && left->outcome == Tour::Outcome::Left && left->reason == "other_screen");
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        settings.setString("tour.reading", saved);
        ctx->Yield(2);
    };

    /* ── The pseudo-language pass (spec 024, FR-015) ─────────────────
     *
     * Every kaiwa_app screen the host can show, put up in turn. Under the
     * pseudo-language every label that went through the lookup reads
     * "[...]"; a label with letters that does not was written into the code
     * and bypasses it. A button the house helpers drew narrower than its
     * label is reported too. Each screen is captured for a person to look
     * at, in whatever language the run uses - under English these captures
     * are the before-and-after for the conversion.
     *
     * Widgets only: ImGui gives plain text no identity, so this cannot see
     * a stray TextUnformatted. tools/check_lang.py sees those statically.
     */
    test = IM_REGISTER_TEST(engine, "kaiwa_l10n", "pseudo_pass");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        const std::string language(KaiwaUI::Text::currentCode());
        const bool pseudo = language == "pseudo";
        const auto setMode = [](KaiwaMode mode) { kaiwaCurrentMode.store(mode, std::memory_order_relaxed); };
        auto &settings = Settings::SettingsManager::get();
        const std::string savedVersion = settings.getString("app.last_seen_version", "");

        struct Screen
        {
            const char *name = nullptr;
            std::function<void()> show;
            std::function<void()> hide;
            int32_t frames = 0;
            /// The card draws its tabs and buttons only once its lookup has
            /// answered; the pass waits for that, as the card tests do.
            bool waitForCard = false;
        };
        const auto back = [setMode] { setMode(KaiwaMode::Idle); };
        const std::vector<Screen> screens = {
            {"settings", [setMode] { setMode(KaiwaMode::Settings); }, back, 4},
            {"dictionary", [setMode] { setMode(KaiwaMode::Dictionary); }, back, 4},
            {"grammar", [setMode] { setMode(KaiwaMode::GrammarAnalysis); }, back, 4},
            {"anki", [setMode] { setMode(KaiwaMode::AnkiDeckBrowser); }, back, 4},
            {"setup", [setMode] { setMode(KaiwaMode::FirstRun); }, back, 4},
            {"menu", [] { KaiwaMenu::open(true); }, back, 4},
            {"card", [] { showWordCardForTest(kWorld); }, [] { hideWordCardForTest(); }, 4, true},
            {"welcome",
             [setMode]
             {
                 KaiwaUI::Welcome::showWhatsNew();
                 setMode(KaiwaMode::Welcome);
             },
             back, 4},
            {"update_offer", [] { showPromptOverSettings(AppUpdateTestState::UpdateAvailable, "9.9.9"); },
             [] { hidePrompt(); }, 4},
            {"update_downloading", [] { showPromptOverSettings(AppUpdateTestState::UpdateDownloading, "9.9.9"); },
             [] { hidePrompt(); }, 4},
            {"update_ready", [] { showPromptOverSettings(AppUpdateTestState::UpdateReady, "9.9.9"); },
             [] { hidePrompt(); }, 4},
            {"update_current", [] { showPromptOverSettings(AppUpdateTestState::UpToDate, ""); }, [] { hidePrompt(); },
             4},
            {"update_failed", [] { showPromptOverSettings(AppUpdateTestState::CheckFailed, ""); }, [] { hidePrompt(); },
             4},
            {"dictionaries_required", [] { showDictionariesOverSettings(PublishedCorpusView{}); },
             [] { hideDictionaries(); }, 4},
            {"dictionaries_downloading",
             []
             {
                 PublishedCorpusView downloading;
                 downloading.running = true;
                 downloading.percent = 40;
                 downloading.stage = "downloading";
                 showDictionariesOverSettings(downloading);
             },
             [] { hideDictionaries(); }, 4},
            {"dictionaries_failed",
             []
             {
                 PublishedCorpusView failed;
                 failed.hasResult = true;
                 failed.stage = "failed";
                 failed.error = "a failure the test made";
                 showDictionariesOverSettings(failed);
             },
             [] { hideDictionaries(); }, 4},
            {"dictionaries_installed",
             [setMode]
             {
                 setMode(KaiwaMode::Settings);
                 noteDictionariesInstalled();
             },
             [] { hideDictionaries(); }, 4},
        };

        int32_t unbracketed = 0;
        int32_t clipped = 0;
        (void)kaiwaTakeClippedLabels(); // whatever earlier tests drew is theirs
        for (const Screen &screen : screens)
        {
            screen.show();
            ctx->Yield(screen.frames);
            if (screen.waitForCard)
            {
                IM_CHECK_NO_RET(waitForCardContent(ctx));
                ctx->Yield(4);
            }

            // The windows first, gathered after: GatherItems runs frames, and
            // ImGui may grow g.Windows under a loop that is still reading it.
            // Every live window, child windows included - GatherItems on a
            // root does not reach into its children, and the card draws its
            // tabs and buttons in children. WasActive, because the test runs
            // mid-frame, before this frame's children have begun.
            struct Shown
            {
                ImGuiID id;
                std::string name;
            };
            std::vector<Shown> windows;
            std::string rootNames;
            for (ImGuiWindow *window : ImGui::GetCurrentContext()->Windows)
            {
                if (!(window->Active || window->WasActive) || window->Hidden || window->RootWindow == nullptr)
                {
                    continue;
                }
                const std::string_view root(window->RootWindow->Name);
                if (root.rfind("Dear ImGui", 0) == 0 || root.rfind("Debug##", 0) == 0)
                {
                    continue;
                }
                windows.push_back({window->ID, window->Name});
                if (window->RootWindow == window)
                {
                    rootNames += std::string(rootNames.empty() ? "" : ", ") + window->Name;
                }
            }
            ctx->LogInfo("%s: mode %d, windows: %s", screen.name,
                         static_cast<int32_t>(kaiwaCurrentMode.load(std::memory_order_relaxed)), rootNames.c_str());

            std::set<ImGuiID> seen;
            for (const Shown &window : windows)
            {
                ImGuiTestItemList items;
                ctx->GatherItems(&items, window.id, -1);
                for (const ImGuiTestItemInfo &item : items)
                {
                    if (!seen.insert(item.ID).second)
                    {
                        continue;
                    }
                    const std::string shown = visibleLabel(item.DebugLabel);
                    const bool hasLetters = std::any_of(shown.begin(), shown.end(), [](uint8_t c)
                                                        { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); });
                    if (pseudo && hasLetters && shown.front() != '[')
                    {
                        ++unbracketed;
                        ctx->LogError("%s: \"%s\" in %s bypasses the lookup", screen.name, shown.c_str(),
                                      window.name.c_str());
                    }
                }
            }
            ctx->LogInfo("%s: %d labelled items examined", screen.name, static_cast<int32_t>(seen.size()));
            for (const auto &c : kaiwaTakeClippedLabels())
            {
                ++clipped;
                ctx->LogError("%s: \"%s\" is %.0f px wide in a %.0f px button", screen.name, c.label.c_str(),
                              static_cast<double>(c.labelWidth), static_cast<double>(c.width));
            }
            const std::string file = captureHostWindow(ctx, language, screen.name);
            ctx->LogInfo("%s: captured %s", screen.name, file.empty() ? "(capture failed)" : file.c_str());

            screen.hide();
            ctx->Yield(2);
        }
        settings.setString("app.last_seen_version", savedVersion);
        settings.save();

        ctx->LogInfo("pseudo pass (%s): %d unbracketed labels, %d clipped labels", language.c_str(), unbracketed,
                     clipped);
        IM_CHECK_EQ(clipped, 0);
        if (pseudo)
        {
            IM_CHECK_EQ(unbracketed, 0);
        }
    };

    /* ── Interface languages (spec 024) ─────────────────────────────
     *
     * The font draws what the translations and the pseudo-language need.
     * A glyph the atlas cannot produce draws nothing at all, so this is
     * checked where the atlas lives, not assumed from the font file: the
     * glyph-range list this application used to pass is exactly what kept
     * Cyrillic out while the font itself had every Russian letter.
     */
    // Buttons grow to their label (FR-009): a width chosen for English is a
    // minimum, never a clip. The one way left to clip - a fill width in too
    // small a space - is what the pseudo pass's clipped count reports.
    test = IM_REGISTER_TEST(engine, "kaiwa_l10n", "buttons_grow_to_their_label");
    test->GuiFunc = [](ImGuiTestContext *)
    {
        ImGui::SetNextWindowSize(ImVec2(700, 300), ImGuiCond_Always);
        ImGui::Begin("L10nButtons", nullptr, ImGuiWindowFlags_NoSavedSettings);
        kaiwaPrimaryButton("A label far longer than the eighty pixels it was given###long", ImVec2(80, 0));
        kaiwaSecondaryButton("OK###short", ImVec2(80, 0));
        kaiwaButton("Another label much longer than its width###plain", ImVec2(60, 0));
        ImGui::BeginChild("narrow", ImVec2(50, 40));
        kaiwaSecondaryButton("Too long to fill fifty pixels###fill", ImVec2(-FLT_MIN, 0));
        ImGui::EndChild();
        ImGui::End();
    };
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        (void)kaiwaTakeClippedLabels();
        ctx->Yield(2);
        ctx->SetRef("L10nButtons");
        const float pad = ImGui::GetStyle().FramePadding.x * 2.0f;
        const ImGuiTestItemInfo longOne = ctx->ItemInfo("###long");
        IM_CHECK_GE(longOne.RectFull.GetWidth() + 0.5f,
                    ImGui::CalcTextSize("A label far longer than the eighty pixels it was given").x + pad);
        IM_CHECK_EQ(ctx->ItemInfo("###short").RectFull.GetWidth(), 80.0f); //-V550
        IM_CHECK_GE(ctx->ItemInfo("###plain").RectFull.GetWidth() + 0.5f,
                    ImGui::CalcTextSize("Another label much longer than its width").x + pad);
        const auto clipped = kaiwaTakeClippedLabels();
        IM_CHECK(!clipped.empty());
        IM_CHECK(!clipped.empty() && clipped.back().label == "Too long to fill fifty pixels");
    };

    // ── A switch changes the words and nothing else (spec 024 T049) ─────
    // FR-019: the open card changes language on the next frame, and keeps
    // its place and size - its widgets' identities do not depend on text.
    test = IM_REGISTER_TEST(engine, "kaiwa_l10n", "switching_keeps_windows");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        const std::string before(KaiwaUI::Text::currentCode());
        const std::string other = before == "ru" ? "en" : "ru";
        showWordCardForTest(kWorld); // 世界
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->Yield(4);
        ctx->SetRef("###KaiwaLensWordInfo");
        ImGuiWindow *card = ctx->GetWindowByRef("");
        IM_CHECK_NO_RET(card != nullptr);
        IM_CHECK_NO_RET(waitForItem(ctx, "##card_tabs/###card.tab.word"));
        if (card != nullptr)
        {
            const ImVec2 pos = card->Pos;
            const ImVec2 size = card->Size;
            const std::string label = ctx->ItemInfo("##card_tabs/###card.tab.word").DebugLabel;
            const std::uint32_t generation = KaiwaUI::Text::generation();

            IM_CHECK_NO_RET(KaiwaUI::Text::setLanguage(other));
            ctx->Yield(1);
            const std::string switched = ctx->ItemInfo("##card_tabs/###card.tab.word").DebugLabel;
            ctx->LogInfo("the Word tab: '%s' -> '%s'", label.c_str(), switched.c_str());
            IM_CHECK_NO_RET(switched != label);
            IM_CHECK_EQ_NO_RET(card->Pos.x, pos.x);   //-V550
            IM_CHECK_EQ_NO_RET(card->Pos.y, pos.y);   //-V550
            IM_CHECK_EQ_NO_RET(card->Size.x, size.x); //-V550
            IM_CHECK_EQ_NO_RET(card->Size.y, size.y); //-V550
            IM_CHECK_NO_RET(KaiwaUI::Text::generation() > generation);
        }
        KaiwaUI::Text::setLanguage(before);
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // ── The language list in Settings (spec 024 T051, FR-014, FR-016) ────
    // Choosing applies at once and is saved; a restart reads it back; the
    // automatic entry saves "" and follows Windows.
    test = IM_REGISTER_TEST(engine, "kaiwa_l10n", "the_language_list_applies_and_remembers");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string before(KaiwaUI::Text::currentCode());
        const std::string savedBefore = settings.getString("ui.language", "");
        const std::string target = before == "ru" ? "en" : "ru";
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(4);
        // The combo sits in a child window, whose items are not reached by a
        // path through its parent: WindowInfo resolves the child, and the
        // clicks are ComboClick's two, by hand, from there.
        openSettingsTab(ctx, "tab_general");
        ImGuiWindow *content = ctx->WindowInfo("//###KaiwaLensSettings/SettingsContent").Window;
        IM_CHECK_NO_RET(content != nullptr);
        const auto pick = [ctx, content](const std::string &id)
        {
            if (content == nullptr)
            {
                return;
            }
            ctx->SetRef(content);
            ctx->ItemClick(ImHashStr("##kaiwa_language", 0, content->GetID("AppearanceFields")));
            ImGuiWindow *popup = ctx->GetWindowByRef("//$FOCUSED");
            IM_CHECK_NO_RET(popup != nullptr);
            if (popup != nullptr)
            {
                ctx->ItemClick(("//" + std::string(popup->Name) + "/**/" + id).c_str());
            }
            ctx->Yield(2);
        };

        pick("###lang_" + target);
        IM_CHECK_STR_EQ_NO_RET(std::string(KaiwaUI::Text::currentCode()).c_str(), target.c_str());
        IM_CHECK_STR_EQ_NO_RET(settings.getString("ui.language", "").c_str(), target.c_str());
        // What a restart does: read the setting and choose again.
        KaiwaUI::Text::init();
        IM_CHECK_STR_EQ_NO_RET(std::string(KaiwaUI::Text::currentCode()).c_str(), target.c_str());

        pick("###lang_auto");
        IM_CHECK_STR_EQ_NO_RET(settings.getString("ui.language", "unset").c_str(), "");
        ctx->LogInfo("automatic chose '%s'", std::string(KaiwaUI::Text::currentCode()).c_str());

        settings.setString("ui.language", savedBefore);
        settings.save();
        KaiwaUI::Text::setLanguage(before);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // Spec 023 FR-025: the 0.40.32 notes send learners to Settings to turn
    // the reading strip off, and Settings had nothing for it (#388). The
    // switch shows the setting's value; it is not toggled here, because the
    // host's config is the owner's.
    test = IM_REGISTER_TEST(engine, "kaiwa_settings", "the_reading_strip_has_a_switch");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(4);
        openSettingsTab(ctx, "tab_watch");
        ImGuiWindow *content = ctx->WindowInfo("//###KaiwaLensSettings/SettingsContent").Window;
        IM_CHECK_NO_RET(content != nullptr);
        if (content != nullptr)
        {
            ctx->SetRef(content);
            const ImGuiTestItemInfo box = ctx->ItemInfo("###settings.strip.enabled", ImGuiTestOpFlags_NoError);
            IM_CHECK_NO_RET(box.ID != 0);
            const bool on = Settings::SettingsManager::get().getBool("strip.enabled", true);
            IM_CHECK_EQ_NO_RET((box.StatusFlags & ImGuiItemStatusFlags_Checked) != 0, on);
        }
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // Spec 027 FR-014: Settings says where the program keeps each kind of
    // file, now that none of it is beside the executable. The section is
    // opened and its button found; it is not pressed, since that would open
    // a file manager on the host's desktop.
    test = IM_REGISTER_TEST(engine, "kaiwa_settings", "the_folders_are_shown");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // From build/bin this is a build tree: every folder is the
        // binary's own, and nothing new is made.
        Kaiwa::Platform::Locations::init("KaiwaLens");
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(4);
        openSettingsTab(ctx, "tab_help");
        ImGuiWindow *content = ctx->WindowInfo("//###KaiwaLensSettings/SettingsContent").Window;
        IM_CHECK_NO_RET(content != nullptr);
        if (content != nullptr)
        {
            ctx->SetRef(content);
            ctx->ItemOpen("###settings.folders");
            ctx->Yield(2);
            const ImGuiTestItemInfo button = ctx->ItemInfo("###settings.folders.open_logs", ImGuiTestOpFlags_NoError);
            IM_CHECK_NO_RET(button.ID != 0);
            const std::string logs = Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::State).string();
            ctx->LogInfo("logs: %s", logs.c_str());
            IM_CHECK_NO_RET(!logs.empty());
            ctx->ItemClose("###settings.folders");
        }
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // 2026-10-02: an install that is behind hears of the newer dictionaries
    // in Settings, with the one action that follows; one that is current is
    // told so and offered nothing; and nothing there draws a progress bar
    // or a status line while no job runs. The build from sources is under
    // Advanced. Captured for a person to look at.
    test = IM_REGISTER_TEST(engine, "kaiwa_settings", "the_dictionaries_say_where_they_stand");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        CorpusOfferView newer;
        newer.checked = true;
        newer.newer = true;
        newer.installed = "20260925";
        newer.published = "20261002";
        newer.downloadBytes = 277000000;
        setCorpusOfferForTests(newer);
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(4);
        openSettingsTab(ctx, "tab_dictionaries");
        ImGuiWindow *content = ctx->WindowInfo("//###KaiwaLensSettings/SettingsContent").Window;
        IM_CHECK_NO_RET(content != nullptr);
        if (content != nullptr)
        {
            const std::string language(KaiwaUI::Text::currentCode());
            ctx->SetRef(content);
            (void)captureHostWindow(ctx, language, "settings_top");
            IM_CHECK_NO_RET(ctx->ItemInfo("###settings.reload", ImGuiTestOpFlags_NoError).ID == 0);

            ctx->ScrollToItemY("###settings.download_dictionaries");
            ctx->Yield(2);
            IM_CHECK_NO_RET(ctx->ItemInfo("###settings.download_dictionaries", ImGuiTestOpFlags_NoError).ID != 0);
            (void)captureHostWindow(ctx, language, "settings_dictionaries_newer");

            // Spec 038: a corpus this version cannot use says so, whether or
            // not kaiwalens.org answered, with the download that mends it.
            CorpusOfferView required;
            required.installed = "20261003";
            required.required = "the corpus has no engine tables";
            setCorpusOfferForTests(required);
            ctx->Yield(3);
            IM_CHECK_NO_RET(ctx->ItemInfo("###settings.download_dictionaries", ImGuiTestOpFlags_NoError).ID != 0);
            (void)captureHostWindow(ctx, language, "settings_dictionaries_required");

            CorpusOfferView current;
            current.checked = true;
            current.installed = "20261002";
            current.published = "20261002";
            setCorpusOfferForTests(current);
            ctx->Yield(3);
            if (!firstRunSetupNeeded())
            {
                IM_CHECK_NO_RET(ctx->ItemInfo("###settings.download_dictionaries", ImGuiTestOpFlags_NoError).ID == 0);
            }

            ctx->ItemOpen("###dict_advanced");
            ctx->Yield(2);
            ctx->ScrollToBottom(content->ID);
            ctx->Yield(2);
            IM_CHECK_NO_RET(ctx->ItemInfo("**/###settings.build_from_source", ImGuiTestOpFlags_NoError).ID != 0);
            (void)captureHostWindow(ctx, language, "settings_dictionaries_advanced");
            ctx->ItemClose("###dict_advanced");
            ctx->ScrollToTop(content->ID);
        }
        setCorpusOfferForTests(CorpusOfferView{});
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // Spec 026 T064: with no tray to put it in, the tray menu is a window.
    // Every entry the tray would hold is a button there, in the tray's
    // order; Escape puts it away. No entry is pressed: each one opens a
    // screen or acts on the host's own configuration.
    test = IM_REGISTER_TEST(engine, "kaiwa_menu", "the_menu_window_offers_the_tray_entries");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        KaiwaMenu::open(true);
        ctx->Yield(4);
        ImGuiWindow *window = ctx->WindowInfo("//###KaiwaLensMenu").Window;
        IM_CHECK_NO_RET(window != nullptr);
        if (window != nullptr)
        {
            ctx->SetRef(window);
            int32_t buttons = 0;
            for (const auto &item : KaiwaTray::buildMenu().items)
            {
                if (item.separator)
                {
                    continue;
                }
                const ImGuiTestItemInfo button = ctx->ItemInfo(item.label.c_str(), ImGuiTestOpFlags_NoError);
                IM_CHECK_NO_RET(button.ID != 0);
                if (button.ID == 0)
                {
                    ctx->LogError("no button for '%s'", item.label.c_str());
                }
                buttons += button.ID != 0 ? 1 : 0;
            }
            IM_CHECK_NO_RET(buttons > 0);
        }
        ctx->KeyPress(ImGuiKey_Escape);
        ctx->Yield(2);
        IM_CHECK_EQ_NO_RET(static_cast<int32_t>(kaiwaCurrentMode.load(std::memory_order_relaxed)),
                           static_cast<int32_t>(KaiwaMode::Idle));
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // ── The update prompt keeps its width through the download ─────────
    // Field report, 0.40.34: once downloaded, the status line set the
    // prompt's width and the buttons' centring pushed it right as the
    // window grew. The width is chosen once, and holds in every state.
    test = IM_REGISTER_TEST(engine, "kaiwa_l10n", "update_prompt_keeps_its_width");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        float widths[3] = {};
        const AppUpdateTestState states[3] = {AppUpdateTestState::UpdateAvailable,
                                              AppUpdateTestState::UpdateDownloading, AppUpdateTestState::UpdateReady};
        for (int32_t i = 0; i < 3; ++i)
        {
            showPromptOverSettings(states[i], "9.9.9");
            ctx->Yield(4);
            ImGuiWindow *prompt = ImGui::FindWindowByName("###KaiwaLensAppUpdate");
            IM_CHECK_NO_RET(prompt != nullptr);
            widths[i] = prompt != nullptr ? prompt->Size.x : 0.0f;
        }
        hidePrompt();
        ctx->Yield(2);
        ctx->LogInfo("prompt widths: available %.0f, downloading %.0f, ready %.0f", static_cast<double>(widths[0]),
                     static_cast<double>(widths[1]), static_cast<double>(widths[2]));
        IM_CHECK_EQ_NO_RET(widths[1], widths[0]); //-V550
        IM_CHECK_EQ_NO_RET(widths[2], widths[0]); //-V550
        // Within the screen margin the prompt allows itself; a long headline
        // wraps rather than pushing past it.
        IM_CHECK_LE_NO_RET(widths[0], ImGui::GetMainViewport()->Size.x * 0.9f);
    };

    // ── With nothing else open, the prompt is the window ────────────────
    // Field report, 0.40.32: in Idle the window is the full-screen
    // overlay, and the prompt painted the whole screen behind itself. The
    // window is fitted to the prompt now; the prompt must fill it, and
    // hold all of itself.
    test = IM_REGISTER_TEST(engine, "kaiwa_l10n", "the_idle_update_prompt_is_its_own_window");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        int32_t x0 = 0, y0 = 0, w0 = 0, h0 = 0;
        glfwGetWindowPos(overlayWindow, &x0, &y0);
        glfwGetWindowSize(overlayWindow, &w0, &h0);

        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        appUpdateSetStateForTests(AppUpdateTestState::UpdateAvailable, "9.9.9");
        ctx->Yield(8);

        int32_t w = 0, h = 0;
        glfwGetWindowSize(overlayWindow, &w, &h);
        ImGuiWindow *prompt = ImGui::FindWindowByName("###KaiwaLensAppUpdate");
        IM_CHECK_NO_RET(prompt != nullptr);
        if (prompt != nullptr)
        {
            ctx->LogInfo("idle: window %dx%d (was %dx%d), prompt %.0fx%.0f", w, h, w0, h0,
                         static_cast<double>(prompt->Size.x), static_cast<double>(prompt->Size.y));
            // Not the whole screen, which was the field report. Not "smaller
            // than the host was": a fresh profile starts the host at the
            // card's default size, narrower than the pseudo-language's prompt, and
            // a window that grows to fit its prompt is doing its job. (A
            // failed check also stops the engine's later calls, so this one
            // used to take the Later lookup below down with it.)
            const GLFWvidmode *screen = glfwGetVideoMode(glfwGetPrimaryMonitor());
            IM_CHECK_NO_RET(screen != nullptr);
            if (screen != nullptr)
            {
                IM_CHECK_LT_NO_RET(w, screen->width);
                IM_CHECK_LT_NO_RET(h, screen->height);
            }
            // The window is the prompt plus ImGui's safe-area padding round it.
            const ImVec2 pad = ImGui::GetStyle().DisplaySafeAreaPadding;
            IM_CHECK_LE_NO_RET(std::abs(prompt->Size.x + pad.x * 2.0f - static_cast<float>(w)), 2.0f);
            IM_CHECK_LE_NO_RET(std::abs(prompt->Size.y + pad.y * 2.0f - static_cast<float>(h)), 2.0f);
            ctx->SetRef("###KaiwaLensAppUpdate");
            const ImGuiTestItemInfo later = ctx->ItemInfo("###update.prompt.later");
            IM_CHECK_NO_RET(later.ID != 0);
            IM_CHECK_LE_NO_RET(later.RectFull.Max.y, static_cast<float>(h));
            IM_CHECK_LE_NO_RET(later.RectFull.Max.x, static_cast<float>(w));
        }
        captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "update_idle");

        appUpdateSetStateForTests(AppUpdateTestState::None, "");
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        g_restoreHost[0] = x0;
        g_restoreHost[1] = y0;
        g_restoreHost[2] = w0;
        g_restoreHost[3] = h0;
        g_restoreHostPending.store(true); // the main loop puts the window back
        ctx->Yield(4);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_l10n", "the_font_draws_cyrillic_and_status_glyphs");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->Yield(1);
        ImFontBaked *baked = ImGui::GetFontBaked();
        IM_CHECK_SILENT(baked != nullptr);
        // Zhe and ya (Russian), the status tick and warning sign
        // (UI-COLOR-003), and hiragana a.
        for (ImWchar c : {ImWchar(0x0416), ImWchar(0x044F), ImWchar(0x2713), ImWchar(0x26A0), ImWchar(0x3042)})
        {
            IM_CHECK_NO_RET(baked->FindGlyphNoFallback(c) != nullptr);
            if (baked->FindGlyphNoFallback(c) == nullptr)
            {
                ctx->LogError("no glyph for U+%04X", static_cast<uint32_t>(c));
            }
        }
        // Every letter the pseudo-language writes.
        const std::string pseudo = KaiwaUI::Lang::pseudo("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
        for (const char *p = pseudo.c_str(); *p != '\0';)
        {
            uint32_t c = 0;
            p += ImTextCharFromUtf8(&c, p, nullptr);
            if (c > 0x7F && baked->FindGlyphNoFallback(static_cast<ImWchar>(c)) == nullptr)
            {
                ctx->LogError("the pseudo-language writes U+%04X, which the font cannot draw", c);
                IM_CHECK_NO_RET(false);
            }
        }
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_welcome", "whats_new_shows_the_shipped_notes");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string savedVersion = settings.getString("app.last_seen_version", "");

        KaiwaUI::Welcome::showWhatsNew();
        kaiwaCurrentMode.store(KaiwaMode::Welcome, std::memory_order_relaxed);
        ctx->Yield(3);

        ctx->SetRef("###KaiwaLensWelcome");
        IM_CHECK_SILENT(waitForItem(ctx, "###welcome.continue"));
        // The way from the notes into the tour, for somebody who updated
        // and has still never been shown around.
        IM_CHECK(ctx->ItemInfo("###welcome.show_tour", ImGuiTestOpFlags_NoError).ID != 0);

        ctx->ItemClick("###welcome.continue");
        ctx->Yield(2);
        IM_CHECK(!KaiwaUI::Welcome::active());

        settings.setString("app.last_seen_version", savedVersion);
        settings.save();
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    /* ── The reading strip (spec 022, US1) ───────────────────────────
     *
     * Not a game screen. Hosted here for the reason the word card is: the
     * strip's DECISIONS are renderer-free and covered by cpp_tests, but
     * the half that measures and blits needs a live font, and kaiwa_app
     * has no harness that can give it one. What these assert is that a
     * real Line survives the round trip through ImGui - the ruby layout,
     * the palette lookup and the wrap - because every one of those is a
     * call that returns nothing visible when it goes wrong.
     */

    // Spec 032 T020 (FR-008): a locked session holds Watch, and unlocking it
    // lets Watch look again at once; the same on every system. The event
    // loop calls onSessionLock for SessionLocked/Unlocked; so does this test.
    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "a_hidden_watch_strip_becomes_visible_without_taking_focus");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        KaiwaUI::HostWindow strip({"Watch visibility regression"});
        IM_CHECK(strip.create());
        Kaiwa::Platform::Overlay::hide(strip.window());
        IM_CHECK(glfwGetWindowAttrib(strip.window(), GLFW_VISIBLE) == GLFW_FALSE);
        const bool hostHadFocus = Kaiwa::Platform::Overlay::isForeground(overlayWindow);
        KaiwaUI::Strip::presentHost(strip.window(), {100.0f, 100.0f, 900.0f, 120.0f});
        ctx->Yield(3);
        IM_CHECK(glfwGetWindowAttrib(strip.window(), GLFW_VISIBLE) == GLFW_TRUE);
        IM_CHECK(!Kaiwa::Platform::Overlay::isForeground(strip.window()));
        IM_CHECK(Kaiwa::Platform::Overlay::isForeground(overlayWindow) == hostHadFocus);
        int32_t x = 0, y = 0, width = 0, height = 0;
        glfwGetWindowPos(strip.window(), &x, &y);
        glfwGetWindowSize(strip.window(), &width, &height);
        IM_CHECK_EQ(x, 100);
        IM_CHECK_EQ(y, 100);
        IM_CHECK_EQ(width, 900);
        IM_CHECK_EQ(height, 120);
        strip.destroy();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_capture", "selection_keeps_source_focus_and_escape_cancels");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        KaiwaUI::HostWindow selection({"Selection focus regression", true});
        IM_CHECK(selection.create());
        glfwSetWindowAttrib(selection.window(), GLFW_DECORATED, GLFW_FALSE);
        const bool hostHadFocus = Kaiwa::Platform::Overlay::isForeground(overlayWindow);
        showSelectionWindow(selection.window());
        ctx->Yield(3);
        IM_CHECK(glfwGetWindowAttrib(selection.window(), GLFW_VISIBLE) == GLFW_TRUE);
        IM_CHECK(glfwGetWindowAttrib(selection.window(), GLFW_MOUSE_PASSTHROUGH) == GLFW_FALSE);
        IM_CHECK(!Kaiwa::Platform::Overlay::isForeground(selection.window()));
        IM_CHECK(Kaiwa::Platform::Overlay::isForeground(overlayWindow) == hostHadFocus);
        for (KaiwaMode mode : {KaiwaMode::OCR, KaiwaMode::WatchSelect})
        {
            kaiwaCurrentMode.store(mode, std::memory_order_relaxed);
            onHotkeyPressed(HOTKEY_DISMISS);
            IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle);
        }
        Kaiwa::Platform::Overlay::setNoActivate(selection.window(), false);
        selection.destroy();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "source_readings_align_and_use_a_transparent_host");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        Strip::Line line;
        line.text = "abcdef";
        Strip::Token first;
        first.surface = "ab";
        first.beginCp = 0;
        first.annotations = std::vector<Nihongo::FuriganaSegment>{{"a", "alpha"}, {"b", ""}};
        Strip::Token second;
        second.surface = "ef";
        second.beginCp = 4;
        second.annotations = std::vector<Nihongo::FuriganaSegment>{{"ef", "echo"}};
        line.tokens = {first, second};
        const std::vector<Strip::SourceLine> sources = {{{100, 180, 200, 40}, 0, 2, false},
                                                        {{340, 180, 40, 200}, 4, 6, true}};
        const auto runs = Strip::sourceReadings(line, sources);
        IM_CHECK_EQ(runs.size(), 2u);
        IM_CHECK_EQ(runs[0].text, "alpha");
        IM_CHECK_EQ(runs[0].anchor.x, 100.0f);
        IM_CHECK_EQ(runs[0].anchor.w, 100.0f);
        IM_CHECK(runs[1].vertical);
        IM_CHECK_EQ(runs[1].anchor.h, 200.0f);
        IM_CHECK(Strip::sourceReadings(line, {}).empty());
        HostWindow readings({"Source readings regression", false, true});
        const bool hostHadFocus = Kaiwa::Platform::Overlay::isForeground(overlayWindow);
        const auto count = Strip::presentSourceReadings(readings, line, sources, {100, 100, 500, 300});
        IM_CHECK_EQ(count, 2u);
        ctx->Yield(2);
        IM_CHECK(glfwGetWindowAttrib(readings.window(), GLFW_VISIBLE) == GLFW_TRUE);
        IM_CHECK(glfwGetWindowAttrib(readings.window(), GLFW_TRANSPARENT_FRAMEBUFFER) == GLFW_TRUE);
        IM_CHECK(!Kaiwa::Platform::Overlay::isForeground(readings.window()));
        IM_CHECK(Kaiwa::Platform::Overlay::isForeground(overlayWindow) == hostHadFocus);
        int vertices = 0;
        readings.frame(
            [&]
            {
                auto *draw = ImGui::GetForegroundDrawList();
                Strip::drawAboveSubtitles(line, sources, 100, 100);
                vertices = draw->VtxBuffer.Size;
            },
            ImVec4(0, 0, 0, 0));
        IM_CHECK_GT(vertices, 0);
        for (auto &word : line.tokens)
        {
            for (auto &segment : *word.annotations)
            {
                segment.furigana.clear();
            }
        }
        Strip::ReadingAppearance off;
        off.hover = false;
        IM_CHECK_EQ(Strip::presentSourceReadings(readings, line, sources, {100, 100, 500, 300}, off), 0u);
        IM_CHECK(glfwGetWindowAttrib(readings.window(), GLFW_VISIBLE) == GLFW_FALSE);
        readings.destroy();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "reading_appearance_changes_ink_outline_and_size");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        Strip::Line line;
        Strip::Token token;
        token.surface = "a";
        token.annotations = std::vector<Nihongo::FuriganaSegment>{{"a", "W"}};
        line.tokens.push_back(token);
        const std::vector<Strip::SourceLine> sources = {{{100, 180, 1000, 40}, 0, 1, false}};
        HostWindow host({"Reading appearance regression", false, true});
        IM_CHECK(host.create());
        host.place(100, 100, 1000, 200);
        host.show();
        Strip::ReadingAppearance style;
        style.color = IM_COL32(0, 0, 100, 255);
        style.sizePercent = 25;
        style.autoContrast = false;
        float smallHeight = 0;
        float largeHeight = 0;
        bool smallColor = false;
        bool darkOutline = false;
        bool lightOutline = false;
        int smallVertices = 0;
        host.frame(
            [&]
            {
                Strip::drawAboveSubtitles(line, sources, 100, 100, style);
                const auto &vertices = ImGui::GetForegroundDrawList()->VtxBuffer;
                smallVertices = vertices.Size;
                float low = 1000, high = -1000;
                smallColor = vertices.Size > 0;
                for (const auto &vertex : vertices)
                {
                    smallColor = smallColor && vertex.col == style.color;
                    low = std::min(low, vertex.pos.y);
                    high = std::max(high, vertex.pos.y);
                }
                smallHeight = high - low;
            },
            ImVec4(0, 0, 0, 0));
        style.sizePercent = 100;
        style.autoContrast = true;
        host.frame(
            [&]
            {
                Strip::drawAboveSubtitles(line, sources, 100, 100, style);
                const auto &vertices = ImGui::GetForegroundDrawList()->VtxBuffer;
                float low = 1000, high = -1000;
                for (const auto &vertex : vertices)
                {
                    darkOutline = darkOutline || vertex.col == IM_COL32(255, 255, 255, 255);
                    low = std::min(low, vertex.pos.y);
                    high = std::max(high, vertex.pos.y);
                }
                largeHeight = high - low;
            },
            ImVec4(0, 0, 0, 0));
        style.color = IM_COL32(255, 255, 0, 255);
        host.frame(
            [&]
            {
                Strip::drawAboveSubtitles(line, sources, 100, 100, style);
                for (const auto &vertex : ImGui::GetForegroundDrawList()->VtxBuffer)
                {
                    lightOutline = lightOutline || vertex.col == IM_COL32(0, 0, 0, 255);
                }
            },
            ImVec4(0, 0, 0, 0));
        ctx->Yield(2);
        host.destroy();
        IM_CHECK_GT(smallVertices, 0);
        IM_CHECK(smallColor);
        IM_CHECK(darkOutline);
        IM_CHECK(lightOutline);
        IM_CHECK_GT(largeHeight, smallHeight);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch_performance", "owned_capture_and_unchanged_frame_gate");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        HostWindow host({"Owned Watch capture profile", false, true});
        IM_CHECK(host.create());
        host.place(100, 100, 1500, 150);
        host.show();
        Kaiwa::Platform::Image capture;
        std::vector<double> reads, conversions, differences;
        Kaiwa::OCR::Raster::Image previous;
        for (int i = 0; i < 65; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            host.frame(
                [&]
                {
                    ImGui::GetForegroundDrawList()->AddText(ImVec2(30, 50), IM_COL32_WHITE,
                                                            "\u9577\u304f\u53b3\u3057\u3044\u590f\u304c\u3088\u3046"
                                                            "\u3084\u304f\u7d42\u308f\u308a\u307e\u3057\u305f");
                },
                ImVec4(0.1f, 0.1f, 0.1f, 1), &capture);
            const auto captured = std::chrono::steady_clock::now();
            const auto frame = Kaiwa::OCR::Raster::toThreeChannel(
                {capture.pixels.data(), capture.width, capture.height, 4, capture.stride});
            const auto converted = std::chrono::steady_clock::now();
            const bool changed = Watch::frameChanged(frame, previous, 2.0);
            const auto compared = std::chrono::steady_clock::now();
            if (i >= 5)
            {
                IM_CHECK(!changed);
                reads.push_back(std::chrono::duration<double, std::milli>(captured - start).count());
                conversions.push_back(std::chrono::duration<double, std::milli>(converted - captured).count());
                differences.push_back(std::chrono::duration<double, std::milli>(compared - converted).count());
            }
            previous = frame;
            if (i % 10 == 0)
            {
                ctx->Yield();
            }
        }
        for (auto *samples : {&reads, &conversions, &differences})
        {
            std::sort(samples->begin(), samples->end());
        }
        std::printf("Watch owned 1500x150 framebuffer: read p50 %.3f / p95 %.3f ms; BGRA conversion %.3f / %.3f ms; "
                    "production diff %.3f / %.3f ms; unchanged frames bypass recognition.\n",
                    reads[30], reads[57], conversions[30], conversions[57], differences[30], differences[57]);
        IM_CHECK(!previous.empty());
        previous.px.assign(previous.px.size(), 255);
        const auto black = Kaiwa::OCR::Raster::Image(previous.width, previous.height, 3);
        IM_CHECK(Watch::frameChanged(black, previous, 2.0));
        previous.px.assign(previous.px.size(), 2);
        IM_CHECK(!Watch::frameChanged(black, previous, 2.0));
        previous.px.assign(previous.px.size(), 3);
        IM_CHECK(Watch::frameChanged(black, previous, 2.0));
        IM_CHECK(Watch::frameChanged(black, {}, 2.0));
        auto sparse = black;
        sparse.row(70)[200 * 3] = 255;
        IM_CHECK(!Watch::frameChanged(black, sparse, 2.0));
        IM_CHECK(Watch::frameChanged(black, sparse, 2.0, {{198, 68, 4, 4}}));
        IM_CHECK(!Watch::frameChanged(black, sparse, 2.0, {{-10, -10, 2, 2}}));
        Watch::FrameMemory memory;
        IM_CHECK(memory.needsRecognition(sparse, 1, {{198, 68, 4, 4}}, false, 2.0));
        IM_CHECK(memory.needsRecognition(black, 1, {}, false, 2.0));                // disappearance
        IM_CHECK(!memory.needsRecognition(black, 1, {}, false, 2.0));               // static gap skips recognition
        IM_CHECK(memory.needsRecognition(sparse, 1, {}, false, 2.0));               // remembered span detects return
        IM_CHECK(memory.needsRecognition(black, 2, {{300, 68, 4, 4}}, false, 2.0)); // new region discards old spans
        IM_CHECK(!memory.needsRecognition(sparse, 2, {}, false, 2.0));
        IM_CHECK(memory.needsRecognition(sparse, 2, {}, true, 2.0)); // confirmation still forces recognition
        // Before any text is located (53317f2ef): a small caption changes its
        // 32 px tiles and is read at once; a change too faint for any tile
        // (one pixel) waits for the bounded probe, and is read then.
        const auto t0 = Watch::FrameMemory::Clock::now();
        auto caption = black;
        for (int32_t y = 64; y < 80; ++y)
        {
            for (int32_t x = 192; x < 240; ++x)
            {
                caption.row(y)[x * 3] = 255;
            }
        }
        Watch::FrameMemory unlocated;
        IM_CHECK(unlocated.needsRecognition(black, 1, {}, false, 2.0, t0));
        IM_CHECK(unlocated.needsRecognition(caption, 1, {}, false, 2.0, t0 + std::chrono::milliseconds(100)));
        Watch::FrameMemory faint;
        IM_CHECK(faint.needsRecognition(black, 1, {}, false, 2.0, t0));
        IM_CHECK(!faint.needsRecognition(sparse, 1, {}, false, 2.0, t0 + std::chrono::milliseconds(100)));
        IM_CHECK(faint.needsRecognition(sparse, 1, {}, false, 2.0, t0 + Watch::FrameMemory::discoveryInterval));
        const bool report = Kaiwa::Metrics::enabled() ? Kaiwa::Metrics::dump("../059-watch-capture-profile") : true;
        IM_CHECK(report);
        host.destroy();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch_comfort", "title_drag_moves_native_host");
    test->TestFunc = [](ImGuiTestContext *)
    {
        using namespace KaiwaUI;
        HostWindow host({"Tuning drag regression", false, false});
        IM_CHECK(host.create());
        host.place(100, 100, 480, 400);
        host.show();
        const auto frame = [&](ImVec2 point, bool down)
        {
            host.withContext([&] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); });
            host.frame(
                [&]
                {
                    ImGui::GetIO().MousePos = point;
                    ImGui::SetNextWindowPos(ImVec2(0, 0));
                    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
                    bool keep = true;
                    ImGui::Begin("Tuning drag regression", &keep, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize);
                    host.dragTitleBar();
                    ImGui::End();
                },
                ImVec4(0, 0, 0, 0));
        };
        frame(ImVec2(50, 10), false);
        frame(ImVec2(50, 10), true);
        frame(ImVec2(90, 40), true);
        int x, y;
        glfwGetWindowPos(host.window(), &x, &y);
        IM_CHECK_EQ(x, 140);
        IM_CHECK_EQ(y, 130);
        frame(ImVec2(50, 10), false);
        // Clicking the content or close button must not initiate a drag.
        for (const ImVec2 point : {ImVec2(50, 100), ImVec2(475, 10)})
        {
            frame(point, true);
            frame(ImVec2(point.x + 40, point.y + 30), true);
            frame(point, false);
        }
        glfwGetWindowPos(host.window(), &x, &y);
        IM_CHECK_EQ(x, 140);
        IM_CHECK_EQ(y, 130);
        host.destroy();
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch_comfort", "meanings_use_sentence_grammar_and_compact_senses");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        auto ready = std::make_shared<std::atomic<bool>>(false);
        auto tokens = std::make_shared<std::vector<Strip::Token>>();
        Tasks::run(
            [tokens, ready]
            {
                *tokens = Watch::tokenize("\u9577\u304f\u53b3\u3057\u3044\u590f\u304c\u3088\u3046\u3084\u304f\u7d42"
                                          "\u308f\u308a\u307e\u3057\u305f");
                ready->store(true);
            });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!ready->load() && std::chrono::steady_clock::now() < deadline)
        {
            ctx->Yield();
        }
        IM_CHECK(ready->load());
        bool particle = false, summer = false, verb = false;
        for (const auto &token : *tokens)
        {
            IM_CHECK(token.inlineMeaning.has_value());
            if (token.surface == "\u304c")
            {
                particle = true;
                IM_CHECK(token.inlineMeaning->empty());
            }
            if (token.surface == "\u590f")
            {
                summer = true;
                IM_CHECK_EQ(*token.inlineMeaning, "summer");
            }
            if (token.surface == "\u7d42\u308f\u308a\u307e\u3057\u305f")
            {
                verb = true;
                IM_CHECK(!token.inlineMeaning->empty());
            }
            IM_CHECK(token.inlineMeaning->find('(') == std::string::npos);
        }
        IM_CHECK(particle && summer && verb);
    };

    // 2026-10-13: "several long cylindrical objects" under 数本 was drawn
    // shrunk to the word's width and could not be read. A meaning keeps the
    // size the learner chose and wraps under its word, two lines at most.
    test = IM_REGISTER_TEST(engine, "kaiwa_watch_comfort", "long_meaning_wraps_instead_of_shrinking");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        Strip::Line line;
        Strip::Token token;
        token.surface = "数本"; // 数本
        token.meaning = "several long cylindrical objects";
        line.tokens.push_back(token);
        // A two-character word, 80 px wide and 40 px tall: the meaning is
        // 14 px at 35 %, and about twice the word's width on one line.
        const std::vector<Strip::SourceLine> sources = {{{100, 200, 80, 40}, 0, 2, false}};
        HostWindow host({"Long meaning regression", false, true});
        IM_CHECK(host.create());
        host.place(100, 100, 400, 400);
        host.show();
        Strip::ReadingAppearance style;
        style.autoContrast = false;
        style.hover = false;
        style.meanings = true;
        style.meaningBelow = true;
        style.meaningSizePercent = 35;
        float top = FLT_MAX, bottom = -FLT_MAX, right = -FLT_MAX;
        host.frame(
            [&]
            {
                Strip::drawSourceMeanings(line, sources, 100, 100, style);
                for (const auto &vertex : ImGui::GetForegroundDrawList()->VtxBuffer)
                {
                    top = std::min(top, vertex.pos.y);
                    bottom = std::max(bottom, vertex.pos.y);
                    right = std::max(right, vertex.pos.x);
                }
            },
            ImVec4(0, 0, 0, 0));
        ctx->Yield(2);
        host.destroy();
        const float size = 40.0f * 0.35f;
        ctx->LogInfo("meaning ink %.1f px tall, right edge %.1f", static_cast<double>(bottom - top),
                     static_cast<double>(right));
        IM_CHECK_GT(bottom - top, size * 1.2f); // a second line, not a shrunk first
        IM_CHECK_LE(bottom - top, size * 2.2f); // and no third
        IM_CHECK_LE(right, 82.0f); // inside its word's column: x 0 to 80 in the host, as drawn from origin 100
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch_comfort", "helpers_move_between_sides_and_offsets");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        Strip::Line line;
        Strip::Token token;
        token.surface = "word";
        token.meaning = "meaning";
        token.annotations = std::vector<Nihongo::FuriganaSegment>{{"word", "W"}};
        line.tokens.push_back(token);
        const std::vector<Strip::SourceLine> sources = {{{100, 200, 240, 40}, 0, 4, false}};
        HostWindow host({"Helper placement regression", false, true});
        IM_CHECK(host.create());
        host.place(100, 100, 400, 400);
        host.show();
        Strip::ReadingAppearance style;
        style.autoContrast = false;
        style.hover = false;
        ImVec2 above, below, shifted, meaningAbove, meaningBelow;
        const auto measure = [&](bool meaning)
        {
            ImVec2 first;
            host.frame(
                [&]
                {
                    if (meaning)
                    {
                        Strip::drawSourceMeanings(line, sources, 100, 100, style);
                    }
                    else
                    {
                        Strip::drawAboveSubtitles(line, sources, 100, 100, style);
                    }
                    const auto &vertices = ImGui::GetForegroundDrawList()->VtxBuffer;
                    if (vertices.Size > 0)
                    {
                        first = vertices[0].pos;
                    }
                },
                ImVec4(0, 0, 0, 0));
            return first;
        };
        above = measure(false);
        style.below = true;
        below = measure(false);
        style.offsetX = 12;
        style.offsetY = 18;
        shifted = measure(false);
        style.meanings = true;
        style.meaningBelow = false;
        meaningAbove = measure(true);
        style.meaningBelow = true;
        meaningBelow = measure(true);
        ctx->Yield(2);
        host.destroy();
        IM_CHECK(below.y > above.y + 40);
        IM_CHECK(shifted.x == below.x + 12);
        IM_CHECK(shifted.y == below.y + 18);
        IM_CHECK(meaningBelow.y > meaningAbove.y + 40);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch_comfort", "source_hover_previews_and_explicit_card_action");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        auto &settings = Settings::SettingsManager::get();
        const float delay = settings.getFloat("strip.hover_delay_ms", 350);
        settings.setFloat("strip.hover_delay_ms", 0);
        Strip::Line line;
        line.text = "word-info-regression";
        Strip::Token token;
        token.surface = "word";
        token.meaning = "first dictionary meaning";
        line.tokens.push_back(token);
        std::vector<Strip::SourceLine> sources = {{{100, 200, 240, 40}, 0, 4, false}};
        HostWindow host({"Word information regression", false, true});
        IM_CHECK(host.create());
        host.place(100, 100, 500, 400);
        host.show();
        Strip::ReadingAppearance style;
        Strip::SourceInteraction info;
        const auto frame = [&](ImVec2 point, bool down)
        {
            host.withContext([&] { ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); });
            host.frame(
                [&]
                {
                    ImGui::GetIO().MousePos = point;
                    ImGui::UpdateHoveredWindowAndCaptureFlags(point);
                    info = Strip::drawSourceWordInfo(line, sources, 100, 100, style);
                },
                ImVec4(0, 0, 0, 0));
        };
        frame(ImVec2(50, 120), false);
        frame(ImVec2(50, 120), false);
        IM_CHECK_EQ(info.token, 0);
        IM_CHECK_GT(info.input.w, 0.0f);
        IM_CHECK_GT(info.cardButton.w, 0.0f);
        const auto preview = info.input;
        // Walk through the gap instead of teleporting to the button. The
        // preview used to disappear on this single intervening frame.
        frame(ImVec2(50, 141), false);
        IM_CHECK_EQ(info.token, 0);
        IM_CHECK_GT(info.cardButton.w, 0.0f);
        // A second source line can sit underneath the preview. Its word
        // must not take the hover away while the preview is being read.
        Strip::Token underneath = token;
        underneath.surface = "next";
        underneath.beginCp = 4;
        underneath.endCp = 8;
        line.tokens.push_back(underneath);
        sources.push_back({{100, 250, 240, 40}, 4, 8, false});
        frame(ImVec2(preview.x + 10, preview.y + 20), false);
        IM_CHECK_EQ(info.token, 0);
        IM_CHECK_EQ(info.input.x, preview.x);
        IM_CHECK_EQ(info.input.y, preview.y);
        sources[0].box.x += 8;
        sources[0].box.y += 4;
        frame(ImVec2(50, 120), false);
        IM_CHECK_EQ(info.input.x, preview.x);
        IM_CHECK_EQ(info.input.y, preview.y);
        const ImVec2 button(info.cardButton.x + info.cardButton.w / 2, info.cardButton.y + info.cardButton.h / 2);
        frame(button, true);
        frame(button, false);
        const bool clicked = info.openCard;
        frame(ImVec2(480, 380), false);
        IM_CHECK_EQ(info.token, -1);
        style.hover = false;
        frame(ImVec2(50, 120), false);
        settings.setFloat("strip.hover_delay_ms", delay);
        ctx->Yield(2);
        host.destroy();
        IM_CHECK(clicked);
        IM_CHECK_EQ(info.token, -1);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch_comfort", "tuning_preserves_watch_and_remains_nonactivating");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        auto game = std::make_shared<HostWindow>(HostWindow::Options{"Borderless source regression", true});
        auto created = std::make_shared<std::atomic<bool>>(false);
        Tasks::post(
            [game, created]
            {
                if (game->create())
                {
                    glfwSetWindowAttrib(game->window(), GLFW_DECORATED, GLFW_FALSE);
                    int x = 0, y = 0, w = 640, h = 480;
                    if (auto monitor = glfwGetPrimaryMonitor())
                    {
                        glfwGetMonitorWorkarea(monitor, &x, &y, &w, &h);
                    }
                    game->place(x, y, w, h);
                    game->show();
                    game->frame([] {}, ImVec4(0.1f, 0.4f, 0.2f, 1));
                    created->store(true);
                }
            });
        ctx->Yield(4);
        IM_CHECK(created->load());
        const bool sourceHadFocus = Kaiwa::Platform::Overlay::isForeground(game->window());
        if (!sourceHadFocus)
        {
            ctx->LogWarning("Focused-game check unavailable: Windows refused foreground activation; verifying tuning "
                            "stays nonactivating.");
        }
        kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
        Tasks::post([] { onHotkeyPressed(HOTKEY_WATCH_TUNING); });
        ctx->Yield(4);
        IM_CHECK(WatchTuning::visible());
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch);
        IM_CHECK(!WatchTuning::foreground());
        if (sourceHadFocus)
        {
            IM_CHECK(Kaiwa::Platform::Overlay::isForeground(game->window()));
        }
        Tasks::post([] { onHotkeyPressed(HOTKEY_DISMISS); });
        ctx->Yield(3);
        IM_CHECK(!WatchTuning::visible());
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch);
        Tasks::post([game] { game->destroy(); });
        ctx->Yield(2);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // Owner, 2026-10-13: "Watch mode should not be disablable other than
    // pressing its hotkey again. ESC etc should not disable it." Escape,
    // a window closing to Idle and the capture hotkey all leave it on; the
    // Watch hotkey alone ends it. Hotkeys go through Tasks::post, off the
    // test coroutine, as a real press would arrive.
    test = IM_REGISTER_TEST(engine, "kaiwa_watch_comfort", "only_its_hotkey_ends_watch");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        kaiwaWatchOn.store(true, std::memory_order_relaxed);
        kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
        ctx->Yield(2);

        Tasks::post([] { onHotkeyPressed(HOTKEY_DISMISS); });
        ctx->Yield(3);
        IM_CHECK_NO_RET(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch);

        // Settings opened while watching, then closed: it closes to Idle,
        // which is Watch while Watch is on.
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(2);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
        IM_CHECK_NO_RET(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch);

        Tasks::post([] { onHotkeyPressed(HOTKEY_CAPTURE_SCREEN); });
        ctx->Yield(3);
        IM_CHECK_NO_RET(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch);

        Tasks::post([] { onHotkeyPressed(HOTKEY_WATCH); });
        ctx->Yield(3);
        IM_CHECK_NO_RET(!kaiwaWatchOn.load(std::memory_order_relaxed));
        IM_CHECK_NO_RET(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle);

        kaiwaWatchOn.store(false, std::memory_order_relaxed);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch_comfort", "profile_real_word_preparation_and_overlay_rendering");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        auto line = std::make_shared<Strip::Line>();
        line->text = "長く厳しい夏がようやく終わりました";
        auto ready = std::make_shared<std::atomic<bool>>(false);
        auto times = std::make_shared<std::vector<double>>();
        Kaiwa::Metrics::reset();
        Tasks::run(
            [line, ready, times]
            {
                for (int i = 0; i < 3; ++i)
                {
                    const auto start = std::chrono::steady_clock::now();
                    line->tokens = Watch::tokenize(line->text);
                    for (auto &token : line->tokens)
                    {
                        token.annotations = Nihongo::readingAnnotations(token.surface, token.dictionaryForm,
                                                                        token.reading, "romaji", "all");
                    }
                    times->push_back(
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
                }
                ready->store(true);
            });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!ready->load() && std::chrono::steady_clock::now() < deadline)
        {
            ctx->Yield();
        }
        IM_CHECK(ready->load());
        IM_CHECK_GT(line->tokens.size(), 0u);
        bool meaning = false;
        for (const auto &token : line->tokens)
        {
            meaning = meaning || !token.meaning.empty();
        }
        IM_CHECK(meaning);
        const std::vector<Strip::SourceLine> sources = {
            {{100, 180, 1100, 50}, 0, static_cast<std::size_t>(PopupText::utf8CharCount(line->text.c_str())), false}};
        HostWindow host({"Watch helper profile", false, true});
        Strip::ReadingAppearance style;
        style.meanings = true;
        style.hover = false;
        for (int i = 0; i < 5; ++i)
        {
            Strip::presentSourceReadings(host, *line, sources, {100, 100, 1100, 350}, style);
        }
        std::vector<double> frames;
        for (int i = 0; i < 120; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            Strip::presentSourceReadings(host, *line, sources, {100, 100, 1100, 350}, style);
            frames.push_back(
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            if (i % 20 == 0)
            {
                ctx->Yield();
            }
        }
        std::sort(frames.begin(), frames.end());
        std::printf("Watch helpers: %zu tokens; metadata cold %.3f ms, warm %.3f / %.3f ms; 120 rendered frames p50 "
                    "%.3f ms, p95 %.3f ms.\n",
                    line->tokens.size(), (*times)[0], (*times)[1], (*times)[2], frames[60], frames[114]);
        // The production source host also reserves space for hover information.
        style.hover = true;
        for (int i = 0; i < 5; ++i)
        {
            Strip::presentSourceReadings(host, *line, sources, {100, 100, 1580, 630}, style);
        }
        frames.clear();
        for (int i = 0; i < 120; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            Strip::presentSourceReadings(host, *line, sources, {100, 100, 1580, 630}, style);
            frames.push_back(
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            if (i % 20 == 0)
            {
                ctx->Yield();
            }
        }
        std::sort(frames.begin(), frames.end());
        std::printf("Watch default hover canvas: 1580x630, 120 frames p50 %.3f ms, p95 %.3f ms.\n", frames[60],
                    frames[114]);
        const bool report = Kaiwa::Metrics::enabled() ? Kaiwa::Metrics::dump("../057-watch-profile") : true;
        host.destroy();
        ctx->Yield(2);
        IM_CHECK(report);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "reading_runs_share_size_even_when_one_needs_shrinking");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        Strip::Line line;
        Strip::Token token;
        token.surface = "abc";
        token.annotations = std::vector<Nihongo::FuriganaSegment>{{"a", "WWWW"}, {"bc", "W"}};
        line.tokens.push_back(token);
        const std::vector<Strip::SourceLine> sources = {{{100, 180, 120, 40}, 0, 3, false}};
        HostWindow host({"Uniform reading size regression", false, true});
        IM_CHECK(host.create());
        host.place(100, 100, 300, 120);
        host.show();
        Strip::ReadingAppearance style;
        style.autoContrast = false;
        float firstHeight = 0, secondHeight = 0;
        int vertexCount = 0;
        host.frame(
            [&]
            {
                Strip::drawAboveSubtitles(line, sources, 100, 100, style);
                const auto &vertices = ImGui::GetForegroundDrawList()->VtxBuffer;
                vertexCount = vertices.Size;
                if (vertices.Size == 20)
                {
                    firstHeight = vertices[2].pos.y - vertices[0].pos.y;
                    secondHeight = vertices[18].pos.y - vertices[16].pos.y;
                }
            },
            ImVec4(0, 0, 0, 0));
        ctx->Yield(2);
        host.destroy();
        IM_CHECK_EQ(vertexCount, 20);
        IM_CHECK_GT(firstHeight, 0.0f);
        IM_CHECK(firstHeight == secondHeight);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "debug_image_contains_excluded_reading_ink");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        Strip::Line line;
        Strip::Token token;
        token.surface = "a";
        token.annotations = std::vector<Nihongo::FuriganaSegment>{{"a", "W"}};
        line.tokens.push_back(token);
        const std::vector<Strip::SourceLine> sources = {{{100, 180, 400, 40}, 0, 1, false}};
        HostWindow host({"Debug reading capture", false, true});
        Kaiwa::Platform::Image ink;
        const auto previous = glfwGetCurrentContext();
        const auto count = Strip::presentSourceReadings(host, line, sources, {100, 100, 400, 100}, {}, &ink);
        IM_CHECK_EQ(count, 1u);
        IM_CHECK(!ink.empty());
        IM_CHECK(glfwGetCurrentContext() == previous);
        const auto area = WatchScreenshot::bounds({100, 180, 400, 40}, ink);
        IM_CHECK_LT(area.y, 180);
        IM_CHECK_LE(area.height, 120);
        IM_CHECK_EQ(area.y + area.height, 220);
        Kaiwa::Platform::Image background;
        background.originX = area.x;
        background.originY = area.y;
        background.width = area.width;
        background.height = area.height;
        background.stride = area.width * 4;
        background.pixels.resize(static_cast<std::size_t>(background.stride) *
                                 static_cast<std::size_t>(background.height));
        for (std::size_t i = 0; i < background.pixels.size(); i += 4)
        {
            background.pixels[i] = 20;
            background.pixels[i + 1] = 30;
            background.pixels[i + 2] = 40;
            background.pixels[i + 3] = 255;
        }
        WatchScreenshot::composite(background, ink);
        bool visibleInk = false;
        for (std::size_t i = 0; i < background.pixels.size(); i += 4)
        {
            visibleInk = visibleInk || background.pixels[i] != 20 || background.pixels[i + 1] != 30 ||
                         background.pixels[i + 2] != 40;
        }
        const auto file = Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::State) / "screenshots" /
                          "reading-composite-regression.png";
        const bool saved = WatchScreenshot::writePng(file, background);
        ctx->Yield(2);
        host.destroy();
        IM_CHECK(visibleInk);
        IM_CHECK(saved);
        IM_CHECK_GT(std::filesystem::file_size(file), 40u);
        // A one-pixel alpha edge must blend premultiplied ink exactly once.
        Kaiwa::Platform::Image base{1, 1, 4, {100, 100, 100, 255}, -20, -30, 1};
        Kaiwa::Platform::Image edge{1, 1, 4, {0, 0, 128, 128}, -20, -30, 1};
        WatchScreenshot::composite(base, edge);
        IM_CHECK_EQ(base.pixels[0], 50);
        IM_CHECK_EQ(base.pixels[2], 178);
        IM_CHECK(!WatchScreenshot::writePng(file.parent_path() / "invalid.png", {}));
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "debug_shortcut_replaces_legacy_dictionary_and_preserves_watch");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const auto saved = settings.getString("hotkeys.dictionary", "Ctrl+Alt+D");
        settings.setString("hotkeys.dictionary", "Alt+Ctrl+S");
        bool migrated = false, screenshotBinding = false;
        for (const auto &[combo, action] : activeHotkeys())
        {
            if (action == "hotkeys.does.dictionary")
            {
                migrated = combo == shownShortcut("Ctrl+Alt+D");
            }
            if (action == "hotkeys.does.watch_screenshot")
            {
                screenshotBinding = combo == shownShortcut("Ctrl+Alt+S");
            }
        }
        settings.setString("hotkeys.dictionary", saved);
        IM_CHECK(migrated);
        IM_CHECK(screenshotBinding);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        KaiwaUI::Tasks::post([] { onHotkeyPressed(HOTKEY_WATCH_SCREENSHOT); });
        ctx->Yield(2);
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle);
        IM_CHECK(CaptureToast::visible());
        KaiwaUI::Tasks::post([] { CaptureToast::hide(); });
        ctx->Yield(2);
        const auto folder = Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::State) / "screenshots";
        std::vector<std::filesystem::path> existing;
        if (std::filesystem::exists(folder))
        {
            for (const auto &entry : std::filesystem::directory_iterator(folder))
            {
                existing.push_back(entry.path());
            }
        }
        setWatchRegion(100, 100, 40, 30);
        kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
        const bool hadFocus = Kaiwa::Platform::Overlay::isForeground(overlayWindow);
        KaiwaUI::Tasks::post([] { onHotkeyPressed(HOTKEY_WATCH_SCREENSHOT); });
        ctx->Yield(2);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        std::filesystem::path picture;
        while ((picture.empty() || !CaptureToast::visible()) && std::chrono::steady_clock::now() < deadline)
        {
            ctx->Yield();
            if (std::filesystem::exists(folder))
            {
                for (const auto &entry : std::filesystem::directory_iterator(folder))
                {
                    if (std::find(existing.begin(), existing.end(), entry.path()) == existing.end() &&
                        std::filesystem::file_size(entry.path()) > 40)
                    {
                        picture = entry.path();
                    }
                }
            }
        }
        IM_CHECK(!picture.empty());
        IM_CHECK(kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch);
        IM_CHECK(Kaiwa::Platform::Overlay::isForeground(overlayWindow) == hadFocus);
        IM_CHECK_GT(std::filesystem::file_size(picture), 40u);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        KaiwaUI::Tasks::post([] { CaptureToast::hide(); });
        ctx->Yield(2);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "source_overlay_does_not_enter_screen_capture");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        KaiwaUI::HostWindow background({"Capture background", true});
        IM_CHECK(background.create());
        background.place(200, 200, 400, 300);
        background.show();
        background.frame([] {}, ImVec4(0.1f, 0.7f, 0.2f, 1.0f));
        ctx->Yield(4);
        const Kaiwa::Platform::Rect area{250, 270, 200, 60};
        const auto before = Kaiwa::Platform::ScreenCapture::grab(area);
        IM_CHECK(!before.empty());
        KaiwaUI::Strip::Line line;
        KaiwaUI::Strip::Token token;
        token.surface = "ab";
        token.annotations = std::vector<Nihongo::FuriganaSegment>{{"ab", "VISIBLE READING"}};
        line.tokens.push_back(token);
        const std::vector<KaiwaUI::Strip::SourceLine> sources = {{{250, 300, 200, 40}, 0, 2, false}};
        KaiwaUI::HostWindow readings({"Capture exclusion regression", false, true});
        for (int i = 0; i < 3; ++i)
        {
            KaiwaUI::Strip::presentSourceReadings(readings, line, sources, {250, 250, 200, 100});
            ctx->Yield(2);
        }
        if (!Kaiwa::Platform::Overlay::excludeFromCapture(readings.window()))
        {
            readings.hide();
            ctx->Yield(2);
        }
        const auto after = Kaiwa::Platform::ScreenCapture::grab(area);
        IM_CHECK(!after.empty());
        const bool unchanged = before.pixels == after.pixels;
        auto &settings = Settings::SettingsManager::get();
        const bool previous = settings.getBool("strip.record_helpers", false);
        settings.setBool("strip.record_helpers", true);
        IM_CHECK(!KaiwaUI::Strip::sourceReadingsExcludedFromCapture(readings.window()));
        for (int i = 0; i < 3; ++i)
        {
            KaiwaUI::Strip::presentSourceReadings(readings, line, sources, {250, 250, 200, 100});
            ctx->Yield(2);
        }
        const auto recorded = Kaiwa::Platform::ScreenCapture::grab(area);
        const bool visibleInk = !recorded.empty() && before.pixels != recorded.pixels;
        // Watch uses the same policy guard to hide only for its own capture.
        readings.hide();
        ctx->Yield(2);
        const auto clean = Kaiwa::Platform::ScreenCapture::grab(area);
        const bool cleanCapture = before.pixels == clean.pixels;
        settings.setBool("strip.record_helpers", false);
        for (int i = 0; i < 3; ++i)
        {
            KaiwaUI::Strip::presentSourceReadings(readings, line, sources, {250, 250, 200, 100});
            ctx->Yield(2);
        }
        if (!KaiwaUI::Strip::sourceReadingsExcludedFromCapture(readings.window()))
        {
            readings.hide();
            ctx->Yield(2);
        }
        const auto excludedAgain = Kaiwa::Platform::ScreenCapture::grab(area);
        const bool restored = before.pixels == excludedAgain.pixels;
        settings.setBool("strip.record_helpers", previous);
        readings.destroy();
        background.destroy();
        IM_CHECK(unchanged);
        IM_CHECK(visibleInk);
        IM_CHECK(cleanCapture);
        IM_CHECK(restored);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "reading_scripts_render_the_prepared_annotations");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        const std::array<const char *, 4> modes = {"off", "kana", "romaji", "kiriji"};
        const std::array<std::string, 4> readings = {"", "ねこ", "neko", "нэко"};
        for (size_t i = 0; i < modes.size(); ++i)
        {
            KaiwaUI::Strip::Line line;
            line.text = "猫";
            KaiwaUI::Strip::Token token;
            token.surface = line.text;
            token.dictionaryForm = line.text;
            token.reading = "ねこ";
            line.tokens.push_back(token);
            const auto ready = std::make_shared<std::atomic<bool>>(false);
            KaiwaUI::Tasks::run(
                [line, mode = std::string(modes[i]), ready]() mutable
                {
                    auto &word = line.tokens.front();
                    word.annotations =
                        Nihongo::readingAnnotations(word.surface, word.dictionaryForm, word.reading, mode);
                    KaiwaUI::Tasks::post(
                        [line, ready]
                        {
                            KaiwaUI::Strip::setLine(line);
                            ready->store(true);
                        });
                });
            kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!ready->load() && std::chrono::steady_clock::now() < deadline)
            {
                ctx->Yield();
            }
            IM_CHECK(ready->load());
            ctx->Yield(3);
            const auto &shown = KaiwaUI::Strip::currentLine().tokens.front();
            IM_CHECK(shown.annotations.has_value());
            IM_CHECK_EQ(shown.annotations->front().furigana, readings[i]);
            IM_CHECK_EQ(shown.surface, line.text);
            IM_CHECK(ImGui::FindWindowByName("##KaiwaReadingStrip") != nullptr);
            IM_CHECK_GT(KaiwaUI::Strip::desiredSize(900.0f).w, 0.0f);
        }
        KaiwaUI::Strip::clearLine();
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_settings", "watch_helper_visual_controls_and_placement");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(4);
        openSettingsTab(ctx, "tab_watch");
        ImGuiWindow *content = ctx->WindowInfo("//###KaiwaLensSettings/SettingsContent").Window;
        IM_CHECK(content != nullptr);
        ctx->SetRef(content);
        for (const auto &key :
             {"settings.strip.reading.position", "settings.strip.reading.offset_x", "settings.strip.reading.offset_y",
              "settings.strip.meaning.enabled", "settings.strip.meaning.size", "settings.strip.meaning.position",
              "settings.strip.meaning.offset_x", "settings.strip.meaning.offset_y", "settings.strip.hover.enabled",
              "settings.strip.hover.delay", "settings.strip.recording.enabled", "settings.strip.stability.text",
              "settings.strip.stability.hold", "settings.strip.stability.blank", "settings.strip.stability.stale",
              "settings.strip.stability.position"})
        {
            IM_CHECK(ctx->ItemInfo((std::string("###") + key).c_str(), ImGuiTestOpFlags_NoError).ID != 0);
        }
        auto &settings = Settings::SettingsManager::get();
        const bool recording = settings.getBool("strip.record_helpers", false);
        ctx->ItemClick("###settings.strip.recording.enabled");
        ctx->Yield(2);
        IM_CHECK(settings.getBool("strip.record_helpers", false) != recording);
        ctx->ItemClick("###settings.strip.recording.enabled");
        ctx->Yield(2);
        IM_CHECK(settings.getBool("strip.record_helpers", false) == recording);
        const bool meaning = settings.getBool("strip.meanings", false);
        ctx->ItemClick("###settings.strip.meaning.enabled");
        ctx->Yield(2);
        IM_CHECK(settings.getBool("strip.meanings", false) != meaning);
        ctx->ItemClick("###settings.strip.meaning.enabled");
        ctx->Yield(2);
        IM_CHECK(settings.getBool("strip.meanings", false) == meaning);
        ctx->ItemClick("###settings.strip.reading.position");
        ctx->Yield(2);
        for (const auto &key : {"settings.strip.layer.top", "settings.strip.layer.bottom"})
        {
            IM_CHECK(
                ctx->ItemInfo((std::string("//**/") + KaiwaUI::Text::tr(key)).c_str(), ImGuiTestOpFlags_NoError).ID !=
                0);
        }
        ctx->KeyPress(ImGuiKey_Escape);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_settings", "watch_readings_offer_four_scripts");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        ctx->Yield(4);
        openSettingsTab(ctx, "tab_watch");
        ImGuiWindow *content = ctx->WindowInfo("//###KaiwaLensSettings/SettingsContent").Window;
        IM_CHECK(content != nullptr);
        ctx->SetRef(content);
        IM_CHECK(ctx->ItemInfo("###settings.strip.on_subtitles", ImGuiTestOpFlags_NoError).ID != 0);
        const ImGuiID colorGroup = content->GetID("###settings.strip.reading.color");
        const ImGuiID colorButton = ImHashStr("##ColorButton", 0, colorGroup);
        IM_CHECK(ctx->ItemInfo(colorButton, ImGuiTestOpFlags_NoError).ID != 0);
        ctx->ItemClick(colorButton);
        ctx->Yield(2);
        IM_CHECK(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId));
        ctx->KeyPress(ImGuiKey_Escape);
        ctx->Yield(2);
        for (const auto &key : {"settings.strip.reading.contrast", "settings.strip.reading.size"})
        {
            IM_CHECK(ctx->ItemInfo((std::string("###") + key).c_str(), ImGuiTestOpFlags_NoError).ID != 0);
        }
        ctx->ItemClick("###settings.strip.reading.coverage");
        ctx->Yield(2);
        for (const auto &key : {"settings.strip.reading.kanji_only", "settings.strip.reading.kanji_kana"})
        {
            IM_CHECK(
                ctx->ItemInfo((std::string("//**/") + KaiwaUI::Text::tr(key)).c_str(), ImGuiTestOpFlags_NoError).ID !=
                0);
        }
        ctx->KeyPress(ImGuiKey_Escape);
        ctx->Yield(2);
        ctx->ItemClick("###settings.strip.reading");
        ctx->Yield(3);
        for (const auto &key : {"settings.strip.reading.off", "settings.strip.reading.kana",
                                "settings.strip.reading.romaji", "settings.strip.reading.kiriji"})
        {
            IM_CHECK(
                ctx->ItemInfo((std::string("//**/") + KaiwaUI::Text::tr(key)).c_str(), ImGuiTestOpFlags_NoError).ID !=
                0);
        }
        ctx->KeyPress(ImGuiKey_Escape);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_watch", "locking_pauses_watch");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        IM_CHECK(!watchPausedForLock());
        onSessionLock(true);
        IM_CHECK(watchPausedForLock());
        onSessionLock(true); // a second report of the same lock changes nothing
        IM_CHECK(watchPausedForLock());
        ctx->Yield(2);
        onSessionLock(false);
        IM_CHECK(!watchPausedForLock());
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_strip", "a_line_measures_and_draws");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;

        // 世界 (known), 平和 (learning), 願い (new) - one token per state,
        // so a palette role that was never wired shows up as a crash or as
        // a zero-width run rather than as a colour nobody checked.
        Strip::Token world;
        world.surface = "\xe4\xb8\x96\xe7\x95\x8c";
        world.reading = "\xe3\x81\x9b\xe3\x81\x8b\xe3\x81\x84";
        world.entryId = 1;
        world.familiarity = Familiarity::Known;
        world.distinctDays = 9;

        Strip::Token peace;
        peace.surface = "\xe5\xb9\xb3\xe5\x92\x8c";
        peace.reading = "\xe3\x81\xb8\xe3\x81\x84\xe3\x82\x8f";
        peace.entryId = 2;
        peace.familiarity = Familiarity::Learning;
        peace.distinctDays = 3;

        // No reading and no entry: the word the dictionary does not know.
        // It must still get a row rather than vanishing.
        Strip::Token unknown;
        unknown.surface = "\xe3\x82\xad\xe3\x83\xa9\xe3\x82\xad\xe3\x83\xa9";
        unknown.familiarity = Familiarity::New; //-V1048

        Strip::Line line;
        line.text = world.surface + peace.surface + unknown.surface;
        line.tokens = {world, peace, unknown};
        Strip::setLine(line);
        kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
        ctx->Yield(3);

        ctx->SetRef("##KaiwaReadingStrip");
        IM_CHECK(ctx->ItemInfo("", ImGuiTestOpFlags_NoError).ID != 0 ||
                 ImGui::FindWindowByName("##KaiwaReadingStrip") != nullptr);

        // Measured, not assumed: a strip with three ruby runs in it is
        // wider than one word and taller than one line.
        const Strip::Rect size = Strip::desiredSize(900.0f);
        IM_CHECK_GT(size.w, 60.0f);
        IM_CHECK_GT(size.h, ImGui::GetTextLineHeight());
        IM_CHECK_LE(size.w, 900.0f);

        // The line survives the round trip: the window draws what it was
        // handed and never edits it.
        IM_CHECK(Strip::hasLine());
        IM_CHECK_EQ(Strip::currentLine().tokens.size(), 3u);

        // Spec 025 T015: every word on the strip is an item the engine
        // finds by index, and pointing at one is reported by index - the
        // dwell rule in watch mode reads exactly this.
        IM_CHECK_NO_RET(ctx->ItemInfo("**/###w1", ImGuiTestOpFlags_NoError).ID != 0);
        ctx->MouseMove("**/###w1");
        ctx->Yield(2);
        IM_CHECK_EQ_NO_RET(g_lastStripHover.token, 1);
        ctx->MouseMoveToPos(ImVec2(1.0f, 110.0f));
        ctx->Yield(2);
        IM_CHECK_EQ_NO_RET(g_lastStripHover.token, -1);

        Strip::clearLine();
        IM_CHECK(!Strip::hasLine());
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // Spec 036 US1: the strip's words are as big as the words it read. The
    // glyphs it draws (字's ink at the size it drew at) are within 2 px of
    // the source's; without a measure it keeps its own size; outside the
    // limits it draws at the limit.
    test = IM_REGISTER_TEST(engine, "kaiwa_strip", "the_words_take_the_source_size");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        Strip::Token word;
        word.surface = "\xe4\xb8\x96\xe7\x95\x8c"; // 世界
        word.reading = "\xe3\x81\x9b\xe3\x81\x8b\xe3\x81\x84";
        word.entryId = 1;
        Strip::Line line;
        line.text = word.surface;
        line.tokens = {word};
        kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);

        const auto drawnAt = [&](float glyphSize)
        {
            line.glyphSize = glyphSize;
            Strip::setLine(line);
            ctx->Yield(3);
            return Strip::lastWordSize();
        };
        const auto inkAt = [](float size)
        {
            const ImFontGlyph *glyph = ImGui::GetFont()->GetFontBaked(size)->FindGlyph(static_cast<ImWchar>(0x5B57));
            return glyph->Y1 - glyph->Y0;
        };

        const float own = drawnAt(0.0f);
        IM_CHECK_GT(own, 0.0f);
        for (const float source : {40.0f, 64.0f})
        {
            const float size = drawnAt(source);
            IM_CHECK_LE_NO_RET(std::fabs(inkAt(size) - source), 2.0f);
        }
        // Below half the strip's own size, and above three times it.
        IM_CHECK_LE_NO_RET(std::fabs(drawnAt(4.0f) - own * 0.5f), 0.5f);
        IM_CHECK_LE_NO_RET(std::fabs(drawnAt(4000.0f) - own * 3.0f), 0.5f);
        // And the strip grows with its words.
        line.glyphSize = 30.0f;
        const float smaller = Strip::desiredSize(line, 1800.0f).h;
        line.glyphSize = 60.0f;
        IM_CHECK_GT_NO_RET(Strip::desiredSize(line, 1800.0f).h, smaller);

        Strip::clearLine();
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // Spec 066 T012: Hear's selection preview promises the rows its strip shows.
    test = IM_REGISTER_TEST(engine, "kaiwa_strip", "the_hear_preview_promises_the_strips_rows");
    test->TestFunc = [](ImGuiTestContext *)
    {
        using namespace KaiwaUI;
        Strip::Token word;
        word.surface = "\xe4\xb8\x96\xe7\x95\x8c"; // 世界
        word.reading = "\xe3\x81\x9b\xe3\x81\x8b\xe3\x81\x84";
        word.entryId = 1;
        for (const float px : {24.0f, 32.0f, 48.0f})
        {
            const Strip::Metrics m = Strip::metrics(px);
            Strip::Line line;
            line.fontSize = px;
            line.showTranslation = false;
            line.maxRows = 64;
            line.text = word.surface;
            line.tokens = {word};
            IM_CHECK_LE_NO_RET(std::fabs(Strip::desiredSize(line, 1800.0f).h - (m.rowHeight + 2.0f * m.padY)), 0.5f);

            line.tokens.assign(20, word);
            const Strip::Rect wrapped = Strip::desiredSize(line, 300.0f);
            const auto rows = static_cast<int32_t>(std::lround((wrapped.h - 2.0f * m.padY) / m.rowHeight));
            IM_CHECK_GE_NO_RET(rows, 2);
            IM_CHECK_LE_NO_RET(std::fabs(wrapped.h - (static_cast<float>(rows) * m.rowHeight + 2.0f * m.padY)), 0.5f);
            IM_CHECK_EQ_NO_RET(
                HearLayout::previewFit({}, m.tokenGap, m.rowHeight, m.padX, m.padY, 300.0f, wrapped.h).rows, rows);
            IM_CHECK_EQ_NO_RET(
                HearLayout::previewFit({}, m.tokenGap, m.rowHeight, m.padX, m.padY, 300.0f, wrapped.h - 1.0f).rows,
                rows - 1);
        }
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_strip", "a_line_with_no_words_still_says_something");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        // The menu, the logo, the line of Latin text. buildLine sets
        // noWordsRecognised; the window must show the raw text rather than
        // render an empty box over the video.
        Strip::Line line = Strip::buildLine(
            "NEWS WEB EASY", {}, FamiliarityRule{}, [](const std::string &) { return 0; },
            [](const std::string &) { return false; }, TranslationLine{});
        IM_CHECK(line.noWordsRecognised);
        IM_CHECK_EQ(line.text, std::string("NEWS WEB EASY"));

        Strip::setLine(line);
        kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
        ctx->Yield(3);

        const Strip::Rect size = Strip::desiredSize(900.0f);
        IM_CHECK_GT(size.w, 0.0f);
        IM_CHECK_GT(size.h, 0.0f);

        Strip::clearLine();
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // ── kaiwa_app's update UI ─────────────────────────────────────────
    //
    // Not a game screen, hosted here because this is the only loop in the
    // tree with a GL context and the test engine attached. Each of these
    // three states closed the application with an access violation until
    // 2026-09-18 - ImGui::Begin was called with no frame open - and each
    // was unreachable in the field because the update check pointed at a
    // URL that 404'd. Nothing could have caught it. These are the tests
    // that would have.
    //
    // They assert the window is THERE, which is the whole point: a crash
    // takes the process with it, so a test that gets as far as reading
    // back a window id has already proved the thing that mattered.

    test = IM_REGISTER_TEST(engine, "kaiwa_update", "prompt_draws_when_an_update_is_offered");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showPromptOverSettings(AppUpdateTestState::UpdateAvailable, "9.9.9");
        ctx->Yield(3);
        IM_CHECK(appUpdateUiActive());
        ctx->SetRef("###KaiwaLensAppUpdate");
        IM_CHECK(ctx->ItemInfo("###update.prompt.update", ImGuiTestOpFlags_NoError).ID != 0);
        IM_CHECK(ctx->ItemInfo("###update.prompt.later", ImGuiTestOpFlags_NoError).ID != 0);
        hidePrompt();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_update", "one_acceptance_downloads_and_installs");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        appUpdateOperationForTests(true, false);
        showPromptOverSettings(AppUpdateTestState::UpdateAvailable, "9.9.9");
        ctx->Yield(3);
        ctx->SetRef("###KaiwaLensAppUpdate");
        ctx->ItemClick("###update.prompt.update");
        ctx->Yield(3);
        IM_CHECK(appUpdateInstallerLaunchesForTests() == 0);
        IM_CHECK(ctx->ItemInfo("###update.prompt.install", ImGuiTestOpFlags_NoError).ID == 0);
        ctx->ItemClick("#CLOSE");
        ctx->Yield(3);
        IM_CHECK(!appUpdateUiActive());
        appUpdateCompleteDownloadForTests(false);
        ctx->Yield(3);
        IM_CHECK(appUpdateInstallerLaunchesForTests() == 0);
        ctx->ItemClick("###update.prompt.try_again");
        ctx->Yield(3);
        appUpdateCompleteDownloadForTests(true);
        ctx->Yield(10);
        IM_CHECK(appUpdateInstallerLaunchesForTests() == 1);
        IM_CHECK(ctx->ItemInfo("###update.prompt.try_again", ImGuiTestOpFlags_NoError).ID != 0);
        ctx->Yield(5);
        IM_CHECK(appUpdateInstallerLaunchesForTests() == 1);
        appUpdateOperationForTests(true, true);
        ctx->ItemClick("###update.prompt.try_again");
        ctx->Yield(3);
        appUpdateCompleteDownloadForTests(true, true);
        ctx->Yield(5);
        IM_CHECK(appUpdateInstallerLaunchesForTests() == 0);
        ctx->ItemClick("###update.prompt.update");
        ctx->Yield(3);
        appUpdateCompleteDownloadForTests(true);
        ctx->Yield(10);
        IM_CHECK(appUpdateInstallerLaunchesForTests() == 1);
        IM_CHECK(!appUpdateUiActive());
        appUpdateOperationForTests(false, true);
        hidePrompt();
        ctx->Yield(2);
    };

    // Spec 027 T028: an all-users install this account cannot update says
    // who can, and offers no download to start.
    test = IM_REGISTER_TEST(engine, "kaiwa_update", "an_all_users_update_says_who_can_install_it");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showPromptOverSettings(AppUpdateTestState::AdminRequired, "9.9.9");
        ctx->Yield(3);
        IM_CHECK(appUpdateUiActive());
        ctx->SetRef("###KaiwaLensAppUpdate");
        IM_CHECK(ctx->ItemInfo("###update.prompt.update", ImGuiTestOpFlags_NoError).ID == 0);
        IM_CHECK(ctx->ItemInfo("###update.prompt.later", ImGuiTestOpFlags_NoError).ID != 0);
        hidePrompt();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_update", "up_to_date_notice_draws");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showPromptOverSettings(AppUpdateTestState::UpToDate, "");
        ctx->Yield(3);
        IM_CHECK(appUpdateUiActive());
        hidePrompt();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_update", "check_failed_notice_draws");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showPromptOverSettings(AppUpdateTestState::CheckFailed, "");
        ctx->Yield(3);
        IM_CHECK(appUpdateUiActive());
        hidePrompt();
        ctx->Yield(2);
    };

    // Spec 038, owner 2026-10-04 ("who will visit it? it should be a
    // popup"): dictionaries this version cannot use, or newer ones, are
    // said in a window of their own, not only in Settings. With the
    // download and Not now; then each step of the download, which the
    // prompt follows: its progress with Cancel, installing at once ("no
    // need in a separate action"), Try again after a failure. Nothing is
    // pressed that would download, and the test host never restarts: only
    // the application's loop calls installDownloadedDictionaries.
    test = IM_REGISTER_TEST(engine, "kaiwa_update", "the_dictionaries_prompt_follows_the_download");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        CorpusOfferView required;
        required.installed = "20261003";
        required.required = "the corpus has no engine tables";
        required.downloadBytes = 318999415;
        setCorpusOfferForTests(required);
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        showDictionariesPrompt();
        ctx->Yield(3);
        IM_CHECK_NO_RET(appUpdateUiActive());
        IM_CHECK_NO_RET(ImGui::FindWindowByName("###KaiwaLensDictionaries") != nullptr);
        if (ImGui::FindWindowByName("###KaiwaLensDictionaries") != nullptr)
        {
            const std::string language(KaiwaUI::Text::currentCode());
            ctx->SetRef("###KaiwaLensDictionaries");
            // Each button there, and whole inside the window: a short
            // headline once left Not now half outside it.
            const auto fits = [ctx](const char *id)
            {
                const ImGuiTestItemInfo item = ctx->ItemInfo(id, ImGuiTestOpFlags_NoError);
                const ImGuiWindow *window = ImGui::FindWindowByName("###KaiwaLensDictionaries");
                return item.ID != 0 && window != nullptr && rectFitsInside(id, item.RectFull, windowRect(window));
            };
            IM_CHECK_NO_RET(fits("###update.prompt.download"));
            IM_CHECK_NO_RET(fits("###update.prompt.later"));
            (void)captureHostWindow(ctx, language, "dictionaries_required");

            PublishedCorpusView downloading;
            downloading.running = true;
            downloading.percent = 40;
            downloading.stage = "downloading";
            setPublishedCorpusForTests(downloading);
            ctx->Yield(3);
            IM_CHECK_NO_RET(fits("###setup.cancel"));
            IM_CHECK_NO_RET(ctx->ItemInfo("###update.prompt.download", ImGuiTestOpFlags_NoError).ID == 0);
            (void)captureHostWindow(ctx, language, "dictionaries_downloading");

            // Downloaded, it goes in at once: no step to press.
            PublishedCorpusView downloaded;
            downloaded.hasResult = true;
            downloaded.success = true;
            downloaded.restartNeeded = true;
            downloaded.stage = "ready";
            setPublishedCorpusForTests(downloaded);
            ctx->Yield(3);
            IM_CHECK_NO_RET(ctx->ItemInfo("###update.prompt.download", ImGuiTestOpFlags_NoError).ID == 0);
            IM_CHECK_NO_RET(ctx->ItemInfo("###update.prompt.later", ImGuiTestOpFlags_NoError).ID == 0);
            (void)captureHostWindow(ctx, language, "dictionaries_installing");
            // When it goes in: at once, unless the learner is in the middle
            // of something, which it waits out.
            IM_CHECK_NO_RET(dictionariesInstallDue(downloaded, KaiwaMode::Idle));
            IM_CHECK_NO_RET(dictionariesInstallDue(downloaded, KaiwaMode::Settings));
            IM_CHECK_NO_RET(dictionariesInstallDue(downloaded, KaiwaMode::FirstRun));
            for (const KaiwaMode busy :
                 {KaiwaMode::OCR, KaiwaMode::OCR_result, KaiwaMode::Lookup, KaiwaMode::WatchSelect, KaiwaMode::Watch,
                  KaiwaMode::Welcome, KaiwaMode::Tour, KaiwaMode::Menu})
            {
                IM_CHECK_NO_RET(!dictionariesInstallDue(downloaded, busy));
            }
            // A restart that could not start is said, with Close, and not
            // tried again.
            PublishedCorpusView refused = downloaded;
            refused.restartFailed = true;
            IM_CHECK_NO_RET(!dictionariesInstallDue(refused, KaiwaMode::Idle));
            setPublishedCorpusForTests(refused);
            ctx->Yield(3);
            IM_CHECK_NO_RET(fits("###update.prompt.close"));

            PublishedCorpusView failed;
            failed.hasResult = true;
            failed.stage = "failed";
            failed.error = "a failure the test made";
            setPublishedCorpusForTests(failed);
            ctx->Yield(3);
            IM_CHECK_NO_RET(fits("###update.prompt.try_again"));
            IM_CHECK_NO_RET(fits("###update.prompt.close"));

            // Newer dictionaries, not required: the same window and download.
            setPublishedCorpusForTests(PublishedCorpusView{});
            CorpusOfferView newer;
            newer.checked = true;
            newer.newer = true;
            newer.installed = "20261003";
            newer.published = "20261004";
            newer.downloadBytes = 318999415;
            setCorpusOfferForTests(newer);
            ctx->Yield(3);
            IM_CHECK_NO_RET(fits("###update.prompt.download"));
            IM_CHECK_NO_RET(fits("###update.prompt.later"));
            (void)captureHostWindow(ctx, language, "dictionaries_newer");

            // Not now puts it away.
            ctx->ItemClick("###update.prompt.later");
            ctx->Yield(2);
            IM_CHECK_NO_RET(!appUpdateUiActive());
        }
        hideDictionariesPromptForTests();
        setPublishedCorpusForTests(PublishedCorpusView{});
        setCorpusOfferForTests(CorpusOfferView{});
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // After the restart that installed them, a brief notice says they are in.
    test = IM_REGISTER_TEST(engine, "kaiwa_update", "the_dictionaries_installed_notice_draws");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
        noteDictionariesInstalled();
        ctx->Yield(3);
        IM_CHECK_NO_RET(appUpdateUiActive());
        const ImGuiWindow *notice = ImGui::FindWindowByName("##DictionariesInstalled");
        IM_CHECK_NO_RET(notice != nullptr && (notice->Active || notice->WasActive));
        (void)captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "dictionaries_installed");
        hideDictionariesPromptForTests();
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->Yield(2);
    };

    // At start-up KaiwaLens is in Idle, where the prompt is the window,
    // fitted to it as the update prompt is, whole, with Not now inside.
    test = IM_REGISTER_TEST(engine, "kaiwa_update", "the_idle_dictionaries_prompt_is_its_own_window");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        int32_t x0 = 0, y0 = 0, w0 = 0, h0 = 0;
        glfwGetWindowPos(overlayWindow, &x0, &y0);
        glfwGetWindowSize(overlayWindow, &w0, &h0);

        CorpusOfferView required;
        required.required = "the corpus has no engine tables";
        setCorpusOfferForTests(required);
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        showDictionariesPrompt();
        ctx->Yield(8);

        int32_t w = 0, h = 0;
        glfwGetWindowSize(overlayWindow, &w, &h);
        ImGuiWindow *prompt = ImGui::FindWindowByName("###KaiwaLensDictionaries");
        IM_CHECK_NO_RET(prompt != nullptr);
        if (prompt != nullptr)
        {
            ctx->LogInfo("idle: window %dx%d (was %dx%d), prompt %.0fx%.0f", w, h, w0, h0,
                         static_cast<double>(prompt->Size.x), static_cast<double>(prompt->Size.y));
            const ImVec2 pad = ImGui::GetStyle().DisplaySafeAreaPadding;
            IM_CHECK_LE_NO_RET(std::abs(prompt->Size.x + pad.x * 2.0f - static_cast<float>(w)), 2.0f);
            IM_CHECK_LE_NO_RET(std::abs(prompt->Size.y + pad.y * 2.0f - static_cast<float>(h)), 2.0f);
            ctx->SetRef("###KaiwaLensDictionaries");
            const ImGuiTestItemInfo later = ctx->ItemInfo("###update.prompt.later");
            IM_CHECK_NO_RET(later.ID != 0);
            IM_CHECK_LE_NO_RET(later.RectFull.Max.y, static_cast<float>(h));
            IM_CHECK_LE_NO_RET(later.RectFull.Max.x, static_cast<float>(w));
            captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "dictionaries_idle");
            ctx->ItemClick("###update.prompt.later");
            ctx->Yield(2);
            IM_CHECK_NO_RET(!appUpdateUiActive());
        }

        hideDictionariesPromptForTests();
        setCorpusOfferForTests(CorpusOfferView{});
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        g_restoreHost[0] = x0;
        g_restoreHost[1] = y0;
        g_restoreHost[2] = w0;
        g_restoreHost[3] = h0;
        g_restoreHostPending.store(true); // the main loop puts the window back
        ctx->Yield(4);
    };

    // The speech model prompt (spec 066), shown by the first press of Hear's
    // hotkey in Idle: fitted to itself as the dictionaries prompt is, never the
    // whole screen, and Not now puts it away.
    test = IM_REGISTER_TEST(engine, "kaiwa_update", "the_idle_speech_model_prompt_is_fitted_and_closes");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        int32_t x0 = 0, y0 = 0, w0 = 0, h0 = 0;
        glfwGetWindowPos(overlayWindow, &x0, &y0);
        glfwGetWindowSize(overlayWindow, &w0, &h0);

        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        showSpeechModelPromptForTests(161);
        ctx->Yield(8);

        int32_t w = 0, h = 0;
        glfwGetWindowSize(overlayWindow, &w, &h);
        ImGuiWindow *prompt = ImGui::FindWindowByName("###KaiwaLensSpeechModel");
        IM_CHECK_NO_RET(prompt != nullptr);
        if (prompt != nullptr)
        {
            ctx->LogInfo("idle: window %dx%d (was %dx%d), prompt %.0fx%.0f", w, h, w0, h0,
                         static_cast<double>(prompt->Size.x), static_cast<double>(prompt->Size.y));
            const ImVec2 pad = ImGui::GetStyle().DisplaySafeAreaPadding;
            IM_CHECK_LE_NO_RET(std::abs(prompt->Size.x + pad.x * 2.0f - static_cast<float>(w)), 2.0f);
            IM_CHECK_LE_NO_RET(std::abs(prompt->Size.y + pad.y * 2.0f - static_cast<float>(h)), 2.0f);
            ctx->SetRef("###KaiwaLensSpeechModel");
            const ImGuiTestItemInfo later = ctx->ItemInfo("###update.prompt.later");
            IM_CHECK_NO_RET(later.ID != 0);
            IM_CHECK_LE_NO_RET(later.RectFull.Max.y, static_cast<float>(h));
            IM_CHECK_LE_NO_RET(later.RectFull.Max.x, static_cast<float>(w));
            IM_CHECK_NO_RET(ctx->ItemInfo("###update.prompt.download", ImGuiTestOpFlags_NoError).ID != 0);
            ctx->ItemClick("###update.prompt.later");
            ctx->Yield(2);
            IM_CHECK_NO_RET(!appUpdateUiActive());
        }

        hideSpeechModelPromptForTests();
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        g_restoreHost[0] = x0;
        g_restoreHost[1] = y0;
        g_restoreHost[2] = w0;
        g_restoreHost[3] = h0;
        g_restoreHostPending.store(true); // the main loop puts the window back
        ctx->Yield(4);
    };

    // "Later" must dismiss it. A prompt that cannot be closed is worse
    // than no prompt, and this is the only button a user in a hurry
    // presses.
    // ── The word card (#385) ──────────────────────────────────────────
    //
    // What these can and cannot see, stated plainly.  The native GLFW window
    // now owns moving and resizing; the ImGui card must fill that host and
    // must not be independently draggable inside it.
    //
    // They used to say they could not check the card's CONTENTS, because
    // "no word info ever arrives, even after 60 seconds, and the reason was
    // not found". The reason was the word. The literal read
    //
    //     c3 a4 c2 b8 c2 96 c3 a7 c2 95 c2 8c
    //
    // which is 世界's own UTF-8 (e4 b8 96 e7 95 8c) put through UTF-8 a
    // second time - each byte re-encoded as the code point of the same
    // number. The comment beside it was correct, so the file was never the
    // problem; only the string was. The pipeline was working the whole time
    // and answering, correctly, that this eleven-byte sequence is not a word
    // in JMdict. No wait could have helped.
    //
    // Written as escapes now, in all of them. A Japanese literal that has
    // been through one bad save looks exactly like a lookup that found
    // nothing, and the escapes cannot be re-encoded by an editor.

    test = IM_REGISTER_TEST(engine, "kaiwa_card", "the_card_fills_its_native_host");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest(kWorld); // 世界
        ctx->Yield(8);
        ctx->SetRef("###KaiwaLensWordInfo");
        ImGuiWindow *card = ctx->GetWindowByRef("");
        IM_CHECK(card != nullptr);
        const ImGuiViewport *vp = ImGui::GetMainViewport();
        IM_CHECK_EQ(card->Pos.x, vp->WorkPos.x);   //-V550
        IM_CHECK_EQ(card->Pos.y, vp->WorkPos.y);   //-V550
        IM_CHECK_EQ(card->Size.x, vp->WorkSize.x); //-V550
        IM_CHECK_EQ(card->Size.y, vp->WorkSize.y); //-V550
        hideWordCardForTest();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_card", "outside_click_closes_without_a_focus_transition");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using Kaiwa::Platform::Display::windowRect;
        // The Shift lookup uses this same asynchronous screen-text path.
        // Supply recorded text instead of capturing the learner's desktop.
        for (int pass = 0; pass < 2; ++pass)
        {
            KaiwaUI::Popups::lookupFromScreenText(kWorld, kWorld);
            IM_CHECK_NO_RET(waitForCardContent(ctx));
            ctx->Yield(4);
            const auto rect = windowRect(overlayWindow);
            IM_CHECK(rect.width > 0 && rect.height > 0);
            IM_CHECK(!closeWordInfoOnOutsideClick(rect.x + rect.width / 2, rect.y + rect.height / 2));
            IM_CHECK(kaiwaCurrentMode.load() == KaiwaMode::Lookup);
            // No focus-loss callback is sent, as when the source application
            // already owns focus. An outside press alone must close the card.
            IM_CHECK(closeWordInfoOnOutsideClick(rect.x - 1, rect.y - 1));
            IM_CHECK(kaiwaCurrentMode.load() == KaiwaMode::Idle);
            IM_CHECK(!closeWordInfoOnOutsideClick(rect.x - 1, rect.y - 1));
            ctx->Yield(2);
        }
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // Spec 022 US3: the card's action row. Save and Related words are there
    // for a word the dictionary knows, and Related words opens a panel that
    // always says something - the words, or that none are recorded - rather
    // than an empty space. Save is never pressed here: with Anki running on
    // this machine it would add a real note to the owner's collection.
    // 2026-10-02: the reading in letters, under the kana, in the system the
    // learner chose in Settings; none while it is off (the default). Set
    // in memory only: the host's config is the owner's.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "the_reading_in_letters_follows_the_setting");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        auto &settings = Settings::SettingsManager::get();
        const std::string before = settings.getString("card.romanization", "off");
        settings.setString("card.romanization", "off");
        showWordCardForTest("\xE5\xAE\x89\xE5\x85\xA8"); // 安全
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->Yield(4);
        ImGuiWindow *header = ctx->WindowInfo("//###KaiwaLensWordInfo/##card_header").Window;
        IM_CHECK_NO_RET(header != nullptr);
        if (header != nullptr)
        {
            const float off = header->ContentSize.y;
            settings.setString("card.romanization", "polivanov");
            ctx->Yield(4);
            ctx->LogInfo("header content: %.0f off, %.0f with Polivanov", static_cast<double>(off),
                         static_cast<double>(header->ContentSize.y));
            IM_CHECK_GT_NO_RET(header->ContentSize.y, off);
            (void)captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "card_polivanov");
        }
        settings.setString("card.romanization", before);
        hideWordCardForTest();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_card", "the_card_has_its_action_row");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // Nothing without Japanese reaches the card: it is refused, and the
        // card keeps the word it has (field report, 2026-09-24).
        IM_CHECK_NO_RET(!SnippetProcessor::get().addSnippet(std::string("(ANA) (")));
        showWordCardForTest("\xE5\xAE\x89\xE5\x85\xA8"); // 安全, which records 危険 as its opposite
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->Yield(4);
        IM_CHECK_NO_RET(!failHereOnPurpose(ctx)); // spec 032 T011: the card is up here
        ImGuiWindow *header = ctx->WindowInfo("//###KaiwaLensWordInfo/##card_header").Window;
        IM_CHECK_NO_RET(header != nullptr);
        if (header != nullptr)
        {
            ctx->SetRef(header);
            IM_CHECK_NO_RET(ctx->ItemExists("###card.action.save"));
            IM_CHECK_NO_RET(ctx->ItemExists("###card.action.relations"));
            const float closed = header->ContentSize.y;
            ctx->ItemClick("###card.action.relations");
            ctx->Yield(3);
            ctx->LogInfo("header content: %.0f closed, %.0f with related words", static_cast<double>(closed),
                         static_cast<double>(header->ContentSize.y));
            IM_CHECK_GT_NO_RET(header->ContentSize.y, closed);
            ctx->ItemClick("###card.action.relations");
            ctx->Yield(3);
            IM_CHECK_EQ_NO_RET(header->ContentSize.y, closed); //-V550

            // A related word is a way into its own card: clicking the first
            // one moves the card off 安全 to that word.
            ctx->ItemClick("###card.action.relations");
            // The words come from a query off the UI thread: some frames.
            for (int32_t frame = 0; frame < 600 && ctx->ItemInfo("###related_0_0", ImGuiTestOpFlags_NoError).ID == 0;
                 ++frame)
            {
                ctx->Yield();
            }
            const ImGuiTestItemInfo first = ctx->ItemInfo("###related_0_0", ImGuiTestOpFlags_NoError);
            IM_CHECK_NO_RET(first.ID != 0);
            if (first.ID != 0)
            {
                ctx->ItemClick("###related_0_0");
                bool moved = false;
                for (int32_t frame = 0; frame < 600 && !moved; ++frame)
                {
                    ctx->Yield();
                    const auto info = SnippetProcessor::get().snapshot();
                    moved = info && info->ok && !info->getWords().empty() &&
                            (info->getWords().front().getKanji().empty() ||
                             info->getWords().front().getKanji().front() != "\xE5\xAE\x89\xE5\x85\xA8");
                }
                IM_CHECK_NO_RET(moved);
            }
        }
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // An example sentence on the card is words, not a string: each one the
    // dictionary placed is its own item, and clicking it opens its card
    // (field report, 2026-09-25).
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "example_sentences_are_made_of_words");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest("\xE9\xA3\x9F\xE3\x81\xB9\xE3\x82\x8B"); // 食べる, with examples in any corpus
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        // Examples arrive in the slow pass, after the card has opened.
        bool withExamples = false;
        for (int32_t frame = 0; frame < 1800 && !withExamples; ++frame)
        {
            ctx->Yield();
            const auto info = SnippetProcessor::get().snapshot();
            if (info && info->ok)
            {
                for (const auto &word : info->getWords())
                {
                    withExamples = withExamples || !word.getExamples().empty();
                }
            }
        }
        IM_CHECK_NO_RET(withExamples);
        if (withExamples)
        {
            // The sentences are cut into words once their page is open
            // (SnippetProcessor::requestExampleWords), not before.
            ctx->SetRef("//###KaiwaLensWordInfo");
            ctx->ItemClick("**/###card.tab.examples");
            bool anyWord = false;
            for (int32_t frame = 0; frame < 1800 && !anyWord; ++frame)
            {
                ctx->Yield();
                const auto info = SnippetProcessor::get().snapshot();
                for (const auto &word : info->getWords())
                {
                    for (const auto &example : word.getExamples())
                    {
                        for (const auto &token : example.tokens)
                        {
                            anyWord = anyWord || (token.lookup && !token.word.empty() && !token.meaning.empty());
                        }
                    }
                }
            }
            IM_CHECK_NO_RET(anyWord);
            ctx->Yield(3);
            ImGuiID firstWord = 0;
            for (int32_t t = 0; t < 8 && firstWord == 0; ++t)
            {
                const std::string path = "**/ex/###w" + std::to_string(t);
                firstWord = ctx->ItemInfo(path.c_str(), ImGuiTestOpFlags_NoError).ID;
            }
            IM_CHECK_NO_RET(firstWord != 0);
            if (firstWord != 0)
            {
                const auto before = SnippetProcessor::get().snapshot();
                ctx->ItemClick(firstWord);
                bool moved = false;
                for (int32_t frame = 0; frame < 600 && !moved; ++frame)
                {
                    ctx->Yield();
                    const auto now = SnippetProcessor::get().snapshot();
                    moved = now && now->ok && now != before;
                }
                IM_CHECK_NO_RET(moved);
            }
        }
        hideWordCardForTest();
        ctx->Yield(2);
    };

    /* ── The Japanese text widget (spec 025) ───────────────────────────
     *
     * Every word the widget draws is an item with a stable ID (###w<i>),
     * so a test finds it by index whatever the text or the language, and
     * hover and click come back by index too. A word the dictionary did
     * not place (。 here) is an item but never hovers.
     */
    static JText::Interaction s_jtextSeen;
    test = IM_REGISTER_TEST(engine, "kaiwa_jtext", "words_are_items");
    test->GuiFunc = [](ImGuiTestContext *)
    {
        ImGui::SetNextWindowSize(ImVec2(400, 200), ImGuiCond_Always);
        ImGui::Begin("JTextItems", nullptr, ImGuiWindowFlags_NoSavedSettings);
        JText::Request request;
        const char *words[] = {"\xE7\xA7\x81", "\xE3\x81\xAF", "\xE5\xAD\xA6\xE7\x94\x9F", "\xE3\x81\xA7\xE3\x81\x99",
                               "\xE3\x80\x82"}; // 私 は 学生 です 。
        for (int32_t i = 0; i < 5; ++i)
        {
            JText::Token token;
            token.text = words[i];
            token.actionable = i < 4;
            token.role = static_cast<JText::ColourRole>(static_cast<int32_t>(JText::ColourRole::ExampleWord0) + i % 5);
            request.tokens.push_back(token);
        }
        request.fontSize = ImGui::GetFontSize();
        request.wrap = ImGui::GetContentRegionAvail().x;
        const JText::Layout layout = JText::layout(request, JText::measureWithCurrentFont());
        const JText::Interaction seen = JText::draw("words", layout, request.tokens);
        s_jtextSeen.hovered = seen.hovered;
        if (seen.clicked >= 0)
        {
            s_jtextSeen.clicked = seen.clicked;
        }
        s_jtextSeen.screenRects = seen.screenRects;
        ImGui::End();
    };
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        s_jtextSeen = JText::Interaction{};
        ctx->SetRef("JTextItems");
        ctx->Yield(2);
        IM_CHECK_EQ_NO_RET(s_jtextSeen.screenRects.size(), 5u);
        IM_CHECK_NO_RET(ctx->ItemInfo("**/###w2", ImGuiTestOpFlags_NoError).ID != 0);
        IM_CHECK_NO_RET(ctx->ItemInfo("**/###w4", ImGuiTestOpFlags_NoError).ID != 0);
        ctx->MouseMove("**/###w2");
        ctx->Yield(2);
        IM_CHECK_EQ_NO_RET(s_jtextSeen.hovered, 2);
        ctx->MouseClick(ImGuiMouseButton_Left);
        ctx->Yield(2);
        IM_CHECK_EQ_NO_RET(s_jtextSeen.clicked, 2);
        // The punctuation is an item (so a test can find it) but never
        // hoverable: the pointer goes onto it by position, and nothing
        // reports hover.
        const ImGuiTestItemInfo dot = ctx->ItemInfo("**/###w4");
        ctx->LogInfo("word rects: w2 %.0fx%.0f, w4 %.0fx%.0f at font %.0f",
                     static_cast<double>(s_jtextSeen.screenRects[2].max.x - s_jtextSeen.screenRects[2].min.x),
                     static_cast<double>(s_jtextSeen.screenRects[2].max.y - s_jtextSeen.screenRects[2].min.y),
                     static_cast<double>(dot.RectFull.GetWidth()), static_cast<double>(dot.RectFull.GetHeight()),
                     static_cast<double>(ImGui::GetFontSize()));
        ctx->MouseMoveToPos(dot.RectFull.GetCenter());
        ctx->Yield(2);
        IM_CHECK_EQ_NO_RET(s_jtextSeen.hovered, -1);
        ctx->MouseMoveToPos(ImVec2(1.0f, 1.0f));
        ctx->Yield(2);
    };

    // Spec 025 T014: the Word tab's reading lines, captured so the widget's
    // drawing can be held against the drawing it replaced. The comparison
    // is offline (tests/data/jtext/), by the ruby band's pixel rows.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "reading_lines_capture");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest("\xE9\xA3\x9F\xE3\x81\xB9\xE3\x81\xBE\xE3\x81\x9B\xE3\x82\x93"); // 食べません
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->Yield(6);
        const std::string file =
            captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "card_reading_lines");
        ctx->LogInfo("captured %s", file.c_str());
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // Stroke-order numbers on 大 (reported 2026-09-26: "1" off the canvas's
    // left edge, "3" on the crossing): captured for the eye; the placement
    // rule itself is StrokeNumbers.* in cpp_tests.
    // Spec 032 T041 (spec 010 D001-D003): the Kanji page plays a character's
    // strokes - play, then pause; step forward adds a stroke and step back
    // takes one away; again starts over.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "stroke_playback_controls");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        constexpr uint32_t kBig = 0x5927; // 大, three strokes
        showWordCardForTest("\xE5\xA4\xA7");
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->SetRef("//###KaiwaLensWordInfo");
        ctx->ItemClick("**/###card.tab.kanji");
        ctx->Yield(10); // the strokes arrive from the corpus a frame or two after the card
        const auto playback = [](uint32_t cp)
        {
            const auto &all = cardStateForTests().playback;
            const auto found = all.find(cp);
            return found == all.end() ? KaiwaUI::Card::StrokePlayback{} : found->second;
        };
        IM_CHECK_LT_NO_RET(playback(kBig).strokesDone, 0.0); // the whole drawing at first

        ctx->ItemClick("**/###card.kanji.step_back");
        IM_CHECK_EQ_NO_RET(playback(kBig).strokesDone, 2.0); //-V550 one stroke taken away
        ctx->ItemClick("**/###card.kanji.step_back");
        IM_CHECK_EQ_NO_RET(playback(kBig).strokesDone, 1.0); //-V550
        ctx->ItemClick("**/###card.kanji.step_forward");
        IM_CHECK_EQ_NO_RET(playback(kBig).strokesDone, 2.0); //-V550 one stroke added

        ctx->ItemClick("**/###card.kanji.restart");
        IM_CHECK_NO_RET(playback(kBig).playing);
        ctx->Yield(20);
        const double played = playback(kBig).strokesDone;
        IM_CHECK_GT_NO_RET(played, 0.0); // it moved
        ctx->ItemClick("**/###card.kanji.pause");
        const double paused = playback(kBig).strokesDone;
        IM_CHECK_NO_RET(!playback(kBig).playing);
        ctx->Yield(10);
        IM_CHECK_EQ_NO_RET(playback(kBig).strokesDone, paused); //-V550 and stays where it was paused
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // Spec 032 T046 (spec 011 D002-D003): under 待つ's 待 the Kanji page
    // lists 持, which differs only in the radical; pressing it opens 持's card.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "look_alikes_open_their_card");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest("\xE5\xBE\x85\xE3\x81\xA4"); // 待つ: 待 alone is no word
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->SetRef("//###KaiwaLensWordInfo");
        ctx->ItemClick("**/###card.tab.kanji");
        // The pool is read on a worker the first time a card has kanji.
        const auto start = std::chrono::steady_clock::now();
        while (!Nihongo::LookAlikes::shared().loaded() &&
               std::chrono::steady_clock::now() - start < std::chrono::seconds(30))
        {
            ctx->Yield();
        }
        IM_CHECK_NO_RET(Nihongo::LookAlikes::shared().loaded());
        // The list is under the drawing and its facts, below the page's fold:
        // a clipped item has no label for the engine to find it by.
        ctx->Yield(2);
        ImGuiWindow *page = ctx->WindowInfo("//###KaiwaLensWordInfo/##card_page_content").Window;
        IM_CHECK_NO_RET(page != nullptr);
        if (page != nullptr)
        {
            ctx->ScrollToBottom(page->ID);
        }
        const ImGuiID item = ctx->ItemInfo("**/###card.kanji.look_alike.\xE6\x8C\x81", ImGuiTestOpFlags_NoError).ID;
        IM_CHECK_NO_RET(item != 0);
        if (item != 0)
        {
            const auto before = SnippetProcessor::get().snapshot();
            ctx->ItemClick(item);
            bool opened = false;
            for (int32_t frame = 0; frame < 1800 && !opened; ++frame)
            {
                ctx->Yield();
                const auto now = SnippetProcessor::get().snapshot();
                if (now && now->ok && now != before)
                {
                    for (const auto &word : now->getWords())
                    {
                        for (const auto &kanji : word.getKanji())
                        {
                            opened = opened || kanji.starts_with("\xE6\x8C\x81");
                        }
                    }
                }
            }
            IM_CHECK_NO_RET(opened);
        }
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // Spec 032 T050 (spec 015 C003): 便利 is JMdict's na-adjective and
    // UniDic's noun (普通名詞-形状詞可能; found by probing the JLPT N5 list,
    // 2026-10-02), so the card names both; 待つ, a godan verb to both, names
    // neither.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "both_parts_of_speech_when_they_disagree");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest("\xE4\xBE\xBF\xE5\x88\xA9"); // 便利
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->Yield(3);
        const auto benri = cardPartsOfSpeechForTests();
        IM_CHECK_STR_EQ(benri.first.c_str(), "Na-adjective");
        IM_CHECK_STR_EQ(benri.second.c_str(), "Noun");

        showWordCardForTest("\xE5\xBE\x85\xE3\x81\xA4"); // 待つ
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        bool settled = false;
        for (int32_t frame = 0; frame < 600 && !settled; ++frame)
        {
            ctx->Yield();
            settled = cardPartsOfSpeechForTests().first.empty();
        }
        IM_CHECK_NO_RET(settled);
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // Spec 032 T055 (spec 015 C002): 食べなかった's card has 食べる's
    // conjugation table on its Word page, open, with the past negative row
    // marked as the form looked up.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "conjugation_table_highlights_the_form");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        const char *surface =
            "\xE9\xA3\x9F\xE3\x81\xB9\xE3\x81\xAA\xE3\x81\x8B\xE3\x81\xA3\xE3\x81\x9F"; // 食べなかった
        showWordCardForTest(surface);
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        bool ready = false;
        for (int32_t frame = 0; frame < 600 && !ready; ++frame)
        {
            ctx->Yield();
            ready = !cardConjugationForTests().empty();
        }
        IM_CHECK_NO_RET(ready);
        int32_t marked = 0;
        for (const auto &row : cardConjugationForTests())
        {
            if (row.highlighted)
            {
                ++marked;
                IM_CHECK_STR_EQ(row.form.c_str(), surface);
                IM_CHECK_STR_EQ(row.label.c_str(), "past negative");
            }
        }
        IM_CHECK_EQ(marked, 1);
        ctx->SetRef("//###KaiwaLensWordInfo");
        // The card keeps its page across words: an earlier test may have left
        // it on another.
        ctx->ItemClick("**/###card.tab.word");
        IM_CHECK_NO_RET(ctx->ItemInfo("**/###card.conjugation", ImGuiTestOpFlags_NoError).ID != 0);
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // Spec 032 T060 (spec 012 D002): with 食べる on a word list, the words
    // of 食べる's examples that are 食べる are marked known and the other
    // words counted are marked new; particles are not marked. The list is
    // given to the set directly: the learner's own is not touched.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "examples_mark_known_words");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        const char *taberu = "\xE9\xA3\x9F\xE3\x81\xB9\xE3\x82\x8B"; // 食べる
        const auto ids = Search::DictSearch::sharedInstance()->jmdict->id_by_kanji(taberu);
        IM_CHECK_NO_RET(!ids.empty());
        Notes::KnownWords::shared().buildFromLists({}, {ids.front()});

        showWordCardForTest(taberu);
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->SetRef("//###KaiwaLensWordInfo");
        ctx->ItemClick("**/###card.tab.examples");
        bool marked = false;
        for (int32_t frame = 0; frame < 1800 && !marked; ++frame)
        {
            ctx->Yield();
            marked = std::ranges::any_of(cardExampleMarksForTests(), &ExampleToken::counted);
        }
        IM_CHECK_NO_RET(marked);
        int32_t known = 0;
        int32_t unknown = 0;
        for (const auto &token : cardExampleMarksForTests())
        {
            if (!token.counted)
            {
                IM_CHECK_NO_RET(!token.known);
                continue;
            }
            IM_CHECK_EQ_NO_RET(token.known, token.word == taberu);
            (token.known ? known : unknown)++;
        }
        IM_CHECK_GT_NO_RET(known, 0);
        IM_CHECK_GT_NO_RET(unknown, 0);
        ctx->LogInfo("examples: %d known, %d new", known, unknown);

        Notes::KnownWords::shared().build(); // the learner's own lists again
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // Spec 032 T062 (spec 012 D003): "Add to my words" on 食べる's Word
    // page puts it on the list, and its examples mark 食べる known from then
    // on; pressed again, it comes off. The list is the learner's own, so the
    // test leaves it as it found it.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "adding_a_word_marks_it_known_in_examples");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        const char *taberu = "\xE9\xA3\x9F\xE3\x81\xB9\xE3\x82\x8B"; // 食べる
        showWordCardForTest(taberu);
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        const auto info = SnippetProcessor::get().snapshot();
        IM_CHECK_NO_RET(info && !info->getWords().empty());
        if (!info || info->getWords().empty())
        {
            return;
        }
        const uint32_t id = info->getWords().front().getId();
        const bool listedBefore = Notes::notesIsWordAdded(id, 0);
        ctx->SetRef("//###KaiwaLensWordInfo");
        // The button is under the readings; the page is scrolled to its top
        // in case an earlier press left it elsewhere.
        const auto press = [ctx]
        {
            if (ImGuiWindow *page = ctx->WindowInfo("//###KaiwaLensWordInfo/##card_page_content").Window)
            {
                ctx->ScrollToTop(page->ID);
            }
            ctx->ItemClick("**/###card.my_words");
        };
        ctx->ItemClick("**/###card.tab.word");
        if (listedBefore)
        {
            press(); // off, to start from a word not listed
        }
        IM_CHECK_NO_RET(!Notes::notesIsWordAdded(id, 0));

        press();
        IM_CHECK_NO_RET(Notes::notesIsWordAdded(id, 0));
        IM_CHECK_NO_RET(Notes::KnownWords::shared().contains(taberu));

        ctx->ItemClick("**/###card.tab.examples");
        bool known = false;
        for (int32_t frame = 0; frame < 1800 && !known; ++frame)
        {
            ctx->Yield();
            known = std::ranges::any_of(cardExampleMarksForTests(), [taberu](const ExampleToken &token)
                                        { return token.counted && token.word == taberu && token.known; });
        }
        IM_CHECK_NO_RET(known);

        ctx->ItemClick("**/###card.tab.word");
        press();
        IM_CHECK_NO_RET(!Notes::notesIsWordAdded(id, 0));
        if (listedBefore)
        {
            press(); // as it was
        }
        IM_CHECK_EQ_NO_RET(Notes::notesIsWordAdded(id, 0), listedBefore);
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // Spec 032 T042 (spec 010 E002): every playback step of four kanji is
    // drawn and its geometry hashed against the recorded reference.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "stroke_playback_matches_its_reference");
    test->GuiFunc = [](ImGuiTestContext *)
    {
        if (!g_strokeHashDraw)
        {
            return;
        }
        ImGui::SetNextWindowSize(ImVec2(900, 300), ImGuiCond_Always);
        ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
        ImGui::Begin("StrokeHashes", nullptr, ImGuiWindowFlags_NoSavedSettings);
        for (const StrokeCase &c : kStrokeCases)
        {
            const auto &strokes = KaiwaUI::kanjiStrokesFor(c.cp);
            if (strokes.empty())
            {
                continue; // not loaded yet; the test waits
            }
            for (const double step : strokeSteps(strokes.size()))
            {
                ImDrawList *list = ImGui::GetWindowDrawList();
                const int32_t first = list->VtxBuffer.Size;
                const ImVec2 origin = ImGui::GetCursorScreenPos();
                (void)KaiwaUI::drawKanjiStrokes(strokes, 109.0f, true, step);
                g_strokeHashes[strokeKey(c.cp, step)] = hashVertices(list, first, origin);
                ImGui::SameLine();
            }
            ImGui::NewLine();
        }
        ImGui::End();
    };
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        // The strokes come from the corpus, through the search a looked-up
        // word opens: look one up, and wait for its strokes - not for the
        // card, which this test does not need - then for all four.
        showWordCardForTest("å¤§"); // 大
        // By the clock: a lookup that finds nothing retries a quarter second
        // later, and fast frames pass sooner than that.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (std::chrono::steady_clock::now() < deadline && KaiwaUI::kanjiStrokesFor(0x5927).empty())
        {
            ctx->Yield();
        }
        hideWordCardForTest();
        g_strokeHashDraw = true;
        std::size_t expected = 0;
        bool loaded = false;
        while (!loaded && std::chrono::steady_clock::now() < deadline)
        {
            expected = 0;
            loaded = true;
            for (const StrokeCase &c : kStrokeCases)
            {
                const auto &strokes = KaiwaUI::kanjiStrokesFor(c.cp);
                loaded = loaded && !strokes.empty();
                expected += strokeSteps(strokes.size()).size();
            }
            loaded = loaded && g_strokeHashes.size() >= expected;
            ctx->Yield();
        }
        ctx->Yield(2);
        g_strokeHashDraw = false;
        IM_CHECK(loaded);
        IM_CHECK_EQ(g_strokeHashes.size(), expected);

        const std::filesystem::path file = strokeHashFile();
        if (g_recordStrokeHashes)
        {
            std::ofstream out(file, std::ios::binary);
            for (const auto &[key, hash] : g_strokeHashes)
            {
                out << key << ' ' << hash << '\n';
            }
            ctx->LogInfo("recorded %zu stroke hashes to %s", g_strokeHashes.size(), file.string().c_str());
            return;
        }
        std::ifstream in(file, std::ios::binary);
        IM_CHECK_NO_RET(in.good());
        std::map<std::string, std::string> recorded;
        std::string cp;
        std::string step;
        std::string hash;
        while (in >> cp >> step >> hash)
        {
            recorded[cp + ' ' + step] = hash;
        }
        IM_CHECK_EQ_NO_RET(recorded.size(), g_strokeHashes.size());
        int32_t mismatches = 0;
        for (const auto &[key, now] : g_strokeHashes)
        {
            const auto found = recorded.find(key);
            if (found == recorded.end() || found->second != now)
            {
                ++mismatches;
                ctx->LogError("stroke playback %s: %s, recorded %s", key.c_str(), now.c_str(),
                              found == recorded.end() ? "nothing" : found->second.c_str());
            }
        }
        if (mismatches > 0)
        {
            (void)captureHostWindow(ctx, "en", "stroke_playback_mismatch");
        }
        IM_CHECK_EQ(mismatches, 0);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_card", "stroke_numbers_capture");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest("\xE5\xA4\xA7"); // 大
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->SetRef("//###KaiwaLensWordInfo");
        ctx->ItemClick("**/###card.tab.kanji");
        ctx->Yield(10); // the strokes arrive from the corpus a frame or two after the card
        const std::string file =
            captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "card_stroke_numbers");
        ctx->LogInfo("captured %s", file.c_str());
        // And a dense one, where the clear space is scarce.
        showWordCardForTest("\xE9\xA3\x9F"); // 食
        IM_CHECK_NO_RET(waitForCardContent(ctx));
        ctx->Yield(10);
        ctx->LogInfo(
            "captured %s",
            captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "card_stroke_numbers_dense").c_str());
        hideWordCardForTest();
        ctx->Yield(2);
    };

    // The capture toast (#278), an ImGui window of its own since spec 026
    // T081: shown where it is put, as wide as its words, never taking the
    // focus from what was captured; hidden, gone.
    test = IM_REGISTER_TEST(engine, "kaiwa_popups", "the_capture_toast_shows_and_goes");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        KaiwaUI::Tasks::post([]
                             { CaptureToast::show(KaiwaUI::Text::tr("capture.status.recognizing"), false, 100, 100); });
        ctx->Yield(2);
        const CaptureToast::Snapshot shortOne = CaptureToast::snapshot();
        IM_CHECK(shortOne.shown);
        IM_CHECK(!shortOne.tookFocus);
        IM_CHECK(shortOne.width > 0 && shortOne.height > 0);

        // A long message widens it rather than being cut off (spec 024,
        // FR-009): the dictionary note is the longest the toast says.
        KaiwaUI::Tasks::post(
            [] { CaptureToast::show(KaiwaUI::Text::tr("capture.status.no_dictionary"), true, 100, 100); });
        ctx->Yield(2);
        const CaptureToast::Snapshot longOne = CaptureToast::snapshot();
        IM_CHECK(longOne.shown);
        IM_CHECK(longOne.width > shortOne.width);
        IM_CHECK(!longOne.tookFocus);

        KaiwaUI::Tasks::post([] { CaptureToast::hide(); });
        ctx->Yield(2);
        IM_CHECK(!CaptureToast::snapshot().shown);
    };

    /* ── The capture popups (spec 025 US2) ─────────────────────────────
     *
     * Two hand-written popups, presented the way a capture presents them
     * and drawn in this host's own window. Every behaviour FR-008 lists
     * short of the host window itself: words are items, a hover opens the
     * card, a click pins, Space and Shift+Space step in reading order
     * across popups and skip punctuation, the pin releases when the card
     * closes, punctuation is never looked up, clear() takes it all down.
     */
    test = IM_REGISTER_TEST(engine, "kaiwa_popups", "words_pin_step_and_release");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        using PopupInteraction::WordPosition;
        Popups::setHeadless(true);
        std::vector<Popups::Model> models(2);
        // 向い て い ます 。, with ています as construction 0.
        models[0].box = {40, 40, 360, 110};
        models[0].text = "\xE5\x90\x91\xE3\x81\x84\xE3\x81\xA6\xE3\x81\x84\xE3\x81\xBE\xE3\x81\x99\xE3\x80\x82";
        models[0].words = {{"\xE5\x90\x91\xE3\x81\x84", true, -1},
                           {"\xE3\x81\xA6", true, 0},
                           {"\xE3\x81\x84", true, 0},
                           {"\xE3\x81\xBE\xE3\x81\x99", true, 0},
                           {"\xE3\x80\x82", false, -1}};
        models[0].spanSurfaces = {"\xE3\x81\xA6\xE3\x81\x84\xE3\x81\xBE\xE3\x81\x99"};
        // 世界 は 広い
        models[1].box = {40, 140, 300, 210};
        models[1].text = "\xE4\xB8\x96\xE7\x95\x8C\xE3\x81\xAF\xE5\xBA\x83\xE3\x81\x84";
        models[1].words = {
            {"\xE4\xB8\x96\xE7\x95\x8C", true, -1}, {"\xE3\x81\xAF", true, -1}, {"\xE5\xBA\x83\xE3\x81\x84", true, -1}};
        Popups::present(std::move(models));
        kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
        ctx->Yield(3);
        IM_CHECK_NO_RET(Popups::any());

        ctx->SetRef("##popup0");
        IM_CHECK_NO_RET(ctx->ItemInfo("**/###w0", ImGuiTestOpFlags_NoError).ID != 0);
        IM_CHECK_NO_RET(ctx->ItemInfo("**/###w4", ImGuiTestOpFlags_NoError).ID != 0);

        // Pointing at a word opens its card.
        ctx->MouseMove("**/###w0");
        ctx->Yield(3);
        IM_CHECK_EQ_NO_RET(kaiwaCurrentMode.load(std::memory_order_relaxed), KaiwaMode::Lookup);

        // A click inside the construction pins that word.
        ctx->MouseMove("**/###w2");
        ctx->MouseClick(ImGuiMouseButton_Left);
        ctx->Yield(3);
        IM_CHECK_NO_RET(Popups::pinned().has_value());
        if (Popups::pinned())
        {
            IM_CHECK_EQ_NO_RET(Popups::pinned()->token, 2);
        }

        // Space on the card steps in reading order, over the full stop and
        // into the next popup; Shift+Space steps back. The keys go through
        // the card, as they do in the app: the popups never have the
        // keyboard.
        ctx->KeyPress(ImGuiKey_Space);
        ctx->Yield(2);
        IM_CHECK_NO_RET((Popups::pinned() == WordPosition{0, 3}));
        ctx->KeyPress(ImGuiKey_Space);
        ctx->Yield(2);
        IM_CHECK_NO_RET((Popups::pinned() == WordPosition{1, 0}));
        IM_CHECK_NO_RET(Popups::step(+1));
        IM_CHECK_NO_RET((Popups::pinned() == WordPosition{1, 1}));
        ctx->KeyPress(ImGuiMod_Shift | ImGuiKey_Space);
        ctx->Yield(2);
        IM_CHECK_NO_RET((Popups::pinned() == WordPosition{1, 0}));

        // While pinned, pointing at another word leaves the card alone: had
        // the hover on 広い taken the card, Space would step on from there
        // and wrap round to the first popup.
        ctx->SetRef("##popup1");
        ctx->MouseMove("**/###w2");
        ctx->Yield(3);
        ctx->KeyPress(ImGuiKey_Space);
        ctx->Yield(2);
        IM_CHECK_NO_RET((Popups::pinned() == WordPosition{1, 1}));
        ctx->SetRef("##popup0");

        // The card closes (the first Escape): the pin releases.
        SnippetProcessor::get().clearSnippet();
        kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
        ctx->Yield(3);
        IM_CHECK_NO_RET(!Popups::pinned().has_value());
        // The pointer still rests on 広い: resting is not pointing, so the
        // card stays closed (it reopened every frame at first).
        IM_CHECK_EQ_NO_RET(kaiwaCurrentMode.load(std::memory_order_relaxed), KaiwaMode::OCR_result);

        // Punctuation is an item and never a lookup. A teleport, so the way
        // there crosses no word.
        const ImGuiTestItemInfo dot = ctx->ItemInfo("**/###w4");
        ctx->MouseTeleportToPos(dot.RectFull.GetCenter());
        ctx->Yield(3);
        IM_CHECK_EQ_NO_RET(kaiwaCurrentMode.load(std::memory_order_relaxed), KaiwaMode::OCR_result);

        // The second Escape: everything down.
        Popups::clear();
        IM_CHECK_NO_RET(!Popups::any());
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->MouseMoveToPos(ImVec2(1.0f, 1.0f));
        ctx->Yield(2);
    };

    /* Vertical glyph forms against a browser (spec 025 SC-002, T031).
     *
     * Each set of tests/data/jtext/reference.html drawn by the widget the way
     * the browser sets it - a 32 px em, 10 em columns, no gap - black on
     * white at the page's position, and captured. The judgement is a
     * person's, per glyph, the two captures side by side
     * (tools/render_jtext_reference.py --compare); it lives in
     * tests/data/jtext/judgement.txt and the test reads it: every glyph of
     * the set that the vertical-form table lists must say `matches`.
     */
    struct VerticalSet
    {
        const char *name;
        const char *text;
    };
    static const VerticalSet kVerticalSets[] = {
        // ワールド・ワイド・ウェッブを「世界中」に…広げましょう。
        {"sentence", "\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xE3\x83\xBB\xE3\x83\xAF\xE3\x82\xA4\xE3\x83"
                     "\x89\xE3\x83\xBB\xE3\x82\xA6\xE3\x82\xA7\xE3\x83\x83\xE3\x83\x96\xE3\x82\x92\xE3\x80\x8C\xE4"
                     "\xB8\x96\xE7\x95\x8C\xE4\xB8\xAD\xE3\x80\x8D\xE3\x81\xAB\xE2\x80\xA6\xE5\xBA\x83\xE3\x81\x92"
                     "\xE3\x81\xBE\xE3\x81\x97\xE3\x82\x87\xE3\x81\x86\xE3\x80\x82"},
        // 「」『』（）［］｛｝〈〉《》【】〔〕
        {"brackets", "\xE3\x80\x8C\xE3\x80\x8D\xE3\x80\x8E\xE3\x80\x8F\xEF\xBC\x88\xEF\xBC\x89\xEF\xBC\xBB\xEF\xBC"
                     "\xBD\xEF\xBD\x9B\xEF\xBD\x9D\xE3\x80\x88\xE3\x80\x89\xE3\x80\x8A\xE3\x80\x8B\xE3\x80\x90\xE3"
                     "\x80\x91\xE3\x80\x94\xE3\x80\x95"},
        // ー〜｜‐–—…‥
        {"dashes", "\xE3\x83\xBC\xE3\x80\x9C\xEF\xBD\x9C\xE2\x80\x90\xE2\x80\x93\xE2\x80\x94\xE2\x80\xA6\xE2\x80\xA5"},
        // 、。・
        {"punct", "\xE3\x80\x81\xE3\x80\x82\xE3\x83\xBB"},
        // あぁいぃうぅえぇおぉつっやゃゆゅよょわゎアァイィウゥエェオォツッヤャユュヨョワヮカヵケヶ
        {"smallkana", "\xE3\x81\x82\xE3\x81\x81\xE3\x81\x84\xE3\x81\x83\xE3\x81\x86\xE3\x81\x85\xE3\x81\x88\xE3"
                      "\x81\x87\xE3\x81\x8A\xE3\x81\x89\xE3\x81\xA4\xE3\x81\xA3\xE3\x82\x84\xE3\x82\x83\xE3\x82"
                      "\x86\xE3\x82\x85\xE3\x82\x88\xE3\x82\x87\xE3\x82\x8F\xE3\x82\x8E\xE3\x82\xA2\xE3\x82\xA1"
                      "\xE3\x82\xA4\xE3\x82\xA3\xE3\x82\xA6\xE3\x82\xA5\xE3\x82\xA8\xE3\x82\xA7\xE3\x82\xAA\xE3"
                      "\x82\xA9\xE3\x83\x84\xE3\x83\x83\xE3\x83\xA4\xE3\x83\xA3\xE3\x83\xA6\xE3\x83\xA5\xE3\x83"
                      "\xA8\xE3\x83\xA7\xE3\x83\xAF\xE3\x83\xAE\xE3\x82\xAB\xE3\x83\xB5\xE3\x82\xB1\xE3\x83\xB6"},
    };
    // The engine keeps the name's pointer, so the names outlive it.
    static std::string s_verticalNames[IM_ARRAYSIZE(kVerticalSets)];
    for (int32_t set = 0; set < IM_ARRAYSIZE(kVerticalSets); ++set)
    {
        s_verticalNames[set] = std::string("vertical_column_") + kVerticalSets[set].name;
        test = IM_REGISTER_TEST(engine, "kaiwa_jtext", s_verticalNames[set].c_str());
        test->ArgVariant = set;
        test->GuiFunc = [](ImGuiTestContext *ctx)
        {
            const VerticalSet &vs = kVerticalSets[ctx->Test->ArgVariant];
            // The page's block: 220 x 320 at (20, 20), white, the columns
            // standing against its right edge.
            constexpr float kEm = 32.0f;
            ImGui::SetNextWindowPos(ImVec2(20.0f, 20.0f), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(220.0f, 320.0f), ImGuiCond_Always);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
            ImGui::Begin("JTextVertical", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
            JText::Request request;
            request.direction = JText::Direction::Vertical;
            const JText::Measure measure = JText::measureWithCurrentFont();
            request.fontSize = kEm / measure.em; // ImGui sizes by the line; the page by the em
            request.wrap = 10.0f * kEm;
            request.lineGap = 0.0f;
            // One token per glyph: the columns break every ten, as the page's do.
            const std::string text(vs.text);
            for (std::size_t i = 0; i < text.size();)
            {
                const auto lead = static_cast<uint8_t>(text[i]);
                const std::size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
                JText::Token token;
                token.text = text.substr(i, length);
                request.tokens.push_back(token);
                i += length;
            }
            const JText::Layout layout = JText::layout(request, measure);
            const ImVec2 origin(ImGui::GetWindowPos().x + 220.0f - layout.size.x, ImGui::GetWindowPos().y);
            JText::draw("v", layout, request.tokens, origin);
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
        };
        test->TestFunc = [](ImGuiTestContext *ctx)
        {
            const VerticalSet &vs = kVerticalSets[ctx->Test->ArgVariant];
            ctx->Yield(3);
            const std::string capture = std::string("jtext-vertical-") + vs.name;
            ctx->LogInfo("captured %s",
                         captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), capture).c_str());

            // The verdicts: `<glyph>\t<unjudged|matches|differs>[\t# note]`.
            std::map<std::string, std::string> verdicts;
            std::ifstream file(KAIWA_JTEXT_DATA_DIR "/judgement.txt", std::ios::binary);
            IM_CHECK_NO_RET(file.good());
            std::string line;
            while (std::getline(file, line))
            {
                if (!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                if (line.empty() || line[0] == '#')
                {
                    continue;
                }
                const std::size_t tab = line.find('\t');
                if (tab == std::string::npos)
                {
                    continue;
                }
                const std::size_t end = line.find('\t', tab + 1);
                verdicts[line.substr(0, tab)] =
                    line.substr(tab + 1, end == std::string::npos ? std::string::npos : end - tab - 1);
            }
            // Every glyph of the set the table has something to say about.
            const std::string text(vs.text);
            for (std::size_t i = 0; i < text.size();)
            {
                const auto lead = static_cast<uint8_t>(text[i]);
                const std::size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
                const std::string glyph = text.substr(i, length);
                i += length;
                // Judged: what a column draws differently from a row - the
                // font's vertical glyph, or turned (research R12).
                const JText::VerticalFont *font = JText::installedVerticalFont();
                IM_CHECK_NO_RET(font != nullptr);
                if (font == nullptr)
                {
                    break;
                }
                const JText::VerticalGlyph column = font->glyph(JText::codepoints(glyph).front());
                if (!column.substituted && !column.rotate)
                {
                    continue;
                }
                const auto found = verdicts.find(glyph);
                const std::string verdict = found == verdicts.end() ? "unlisted" : found->second;
                ctx->LogInfo("%s: %s", glyph.c_str(), verdict.c_str());
                IM_CHECK_NO_RET(verdict == "matches");
            }
        };
    }

    /* ImGui widened (spec 025 R12, T043): a kanji beyond U+FFFF, which a
     * 16-bit ImWchar could not name, and one of the font's vertical glyphs,
     * which has no code point and is reached through its alias, are both in
     * the live atlas and have ink.
     */
    test = IM_REGISTER_TEST(engine, "kaiwa_jtext", "the_whole_font_is_reachable");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ImFont *font = ImGui::GetIO().Fonts->Fonts[0];
        ImFontBaked *baked = font->GetFontBaked(42.0f);
        const ImFontGlyph *shikaru = baked->FindGlyphNoFallback(static_cast<ImWchar>(0x20B9F)); // 𠮟
        IM_CHECK_NO_RET(shikaru != nullptr && shikaru->Visible);
        const JText::VerticalFont *vertical = JText::installedVerticalFont();
        IM_CHECK_NO_RET(vertical != nullptr);
        if (vertical != nullptr)
        {
            const JText::VerticalGlyph bar = vertical->glyph(0x30FC); // ー in a column
            IM_CHECK_NO_RET(bar.substituted);
            const ImFontGlyph *alias = baked->FindGlyphNoFallback(static_cast<ImWchar>(bar.draw));
            IM_CHECK_NO_RET(alias != nullptr && alias->Visible);
            // The designed vertical bar stands: taller than it is wide.
            if (alias != nullptr)
            {
                ctx->LogInfo("U+%04X for ー: %.1f x %.1f", bar.draw, static_cast<double>(alias->X1 - alias->X0),
                             static_cast<double>(alias->Y1 - alias->Y0));
                IM_CHECK_NO_RET(alias->Y1 - alias->Y0 > alias->X1 - alias->X0);
            }
            // A row's em dash is the Japanese full-width bar: an em wide.
            const JText::Measure measure = JText::measureWithCurrentFont();
            const float em = measure.em * 42.0f;
            IM_CHECK_NO_RET(std::fabs(measure.width("\xE2\x80\x94", 42.0f) - em) < 0.5f); // —
        }
        // Characters with no ink are not the missing-glyph mark: a thin
        // space is a sixth to a fifth of an em of nothing (the fallback
        // font's own, or Unicode's), a zero-width space, a direction mark and
        // a BOM nothing at all.
        const float emPx = 1000.0f / 1448.0f * 42.0f;
        const ImFontGlyph *thin = baked->FindGlyphNoFallback(static_cast<ImWchar>(0x2009));
        IM_CHECK_NO_RET(thin != nullptr && !thin->Visible);
        if (thin != nullptr)
        {
            ctx->LogInfo("thin space %.2f px of a %.2f px em", static_cast<double>(thin->AdvanceX),
                         static_cast<double>(emPx));
            IM_CHECK_NO_RET(thin->AdvanceX > 0.15f * emPx && thin->AdvanceX < 0.21f * emPx);
        }
        // The fallback font draws at the Japanese font's em: its ə (Latin
        // the Japanese font lacks) stands as tall as the Japanese font's e.
        // The first build was sized by another box and drew 45% larger.
        const ImFontGlyph *schwa = baked->FindGlyphNoFallback(static_cast<ImWchar>(0x0259));
        const ImFontGlyph *e = baked->FindGlyphNoFallback(static_cast<ImWchar>('e'));
        IM_CHECK_NO_RET(schwa != nullptr && schwa->Visible && e != nullptr);
        if (schwa != nullptr && e != nullptr)
        {
            const float ratio = (schwa->Y1 - schwa->Y0) / (e->Y1 - e->Y0);
            ctx->LogInfo("fallback schwa / Japanese font's e, height: %.2f", static_cast<double>(ratio));
            IM_CHECK_NO_RET(ratio > 0.85f && ratio < 1.15f);
        }
        for (const ImWchar invisible :
             {static_cast<ImWchar>(0x200B), static_cast<ImWchar>(0x200E), static_cast<ImWchar>(0xFEFF)})
        {
            const ImFontGlyph *g = baked->FindGlyphNoFallback(invisible);
            IM_CHECK_NO_RET(g != nullptr && !g->Visible && g->AdvanceX == 0.0f); //-V550
        }
    };

    /* Text quality at small sizes (tests/data/jtext/quality.html): the same
     * lines at 11, 13, 16 and 21 px ems and a 13 px column, black on white
     * at the page's positions, captured for tools/render_jtext_reference.py
     * --quality to set beside the browser's. A look, not a gate.
     */
    test = IM_REGISTER_TEST(engine, "kaiwa_jtext", "quality_small_sizes");
    test->GuiFunc = [](ImGuiTestContext *)
    {
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(620.0f, 200.0f), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::Begin("JTextQuality", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        const JText::Measure measure = JText::measureWithCurrentFont();
        const auto tokensOf = [](const char *text)
        {
            std::vector<JText::Token> tokens;
            const std::string s(text);
            for (std::size_t i = 0; i < s.size();)
            {
                const auto lead = static_cast<uint8_t>(s[i]);
                const std::size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
                JText::Token token;
                token.text = s.substr(i, length);
                tokens.push_back(token);
                i += length;
            }
            return tokens;
        };
        // 食べませんでした。「世界中」に広げましょう
        const char *line = "\xE9\xA3\x9F\xE3\x81\xB9\xE3\x81\xBE\xE3\x81\x9B\xE3\x82\x93\xE3\x81\xA7\xE3\x81\x97\xE3"
                           "\x81\x9F\xE3\x80\x82\xE3\x80\x8C\xE4\xB8\x96\xE7\x95\x8C\xE4\xB8\xAD\xE3\x80\x8D\xE3\x81"
                           "\xAB\xE5\xBA\x83\xE3\x81\x92\xE3\x81\xBE\xE3\x81\x97\xE3\x82\x87\xE3\x81\x86";
        const ImVec2 w = ImGui::GetWindowPos();
        const struct
        {
            float em;
            float top;
        } rows[] = {{11.0f, 20.0f}, {13.0f, 45.0f}, {16.0f, 75.0f}, {21.0f, 110.0f}};
        for (const auto &row : rows)
        {
            JText::Request request;
            request.tokens = tokensOf(line);
            request.fontSize = row.em / measure.em;
            request.lineGap = 0.0f;
            const JText::Layout layout = JText::layout(request, measure);
            // The page's line box is one em, the glyph line 1.448 em centred on it.
            JText::draw("q", layout, request.tokens,
                        ImVec2(w.x + 20.0f, w.y + row.top - (request.fontSize - row.em) * 0.5f));
        }
        // ワールド・ワイド・ウェッブを「世界中」に広げましょう。
        const char *column = "\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89\xE3\x83\xBB\xE3\x83\xAF\xE3\x82\xA4\xE3"
                             "\x83\x89\xE3\x83\xBB\xE3\x82\xA6\xE3\x82\xA7\xE3\x83\x83\xE3\x83\x96\xE3\x82\x92\xE3\x80"
                             "\x8C\xE4\xB8\x96\xE7\x95\x8C\xE4\xB8\xAD\xE3\x80\x8D\xE3\x81\xAB\xE5\xBA\x83\xE3\x81\x92"
                             "\xE3\x81\xBE\xE3\x81\x97\xE3\x82\x87\xE3\x81\x86\xE3\x80\x82";
        JText::Request vertical;
        vertical.tokens = tokensOf(column);
        vertical.direction = JText::Direction::Vertical;
        vertical.fontSize = 13.0f / measure.em;
        vertical.wrap = 130.0f;
        vertical.lineGap = 0.0f;
        const JText::Layout columns = JText::layout(vertical, measure);
        JText::draw("c", columns, vertical.tokens, ImVec2(w.x + 500.0f, w.y + 20.0f));
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    };
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->Yield(3);
        ctx->LogInfo("captured %s",
                     captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "jtext-quality").c_str());
    };

    /* A vertical popup (spec 025 T032): ワールド ・ ワイド を 世界 in a box
     * that holds them as two columns. A word is one word down a column -
     * any glyph of it is the word, and its rectangle runs the length of its
     * glyphs - and Space goes from the right column's last word to the
     * left column's first, as a reader does.
     */
    test = IM_REGISTER_TEST(engine, "kaiwa_jtext", "vertical_words_are_words");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        using namespace KaiwaUI;
        using PopupInteraction::WordPosition;
        Popups::setHeadless(true);
        std::vector<Popups::Model> models(1);
        models[0].vertical = true;
        // 60 x 150 with the 4 px padding: the words fit at 23.5 px as two
        // columns, ワールド・ on the right and ワイドを世界 on the left.
        models[0].box = {200, 40, 260, 190};
        models[0].words = {{"\xE3\x83\xAF\xE3\x83\xBC\xE3\x83\xAB\xE3\x83\x89", true, -1}, // ワールド
                           {"\xE3\x83\xBB", false, -1},                                    // ・
                           {"\xE3\x83\xAF\xE3\x82\xA4\xE3\x83\x89", true, -1},             // ワイド
                           {"\xE3\x82\x92", true, -1},                                     // を
                           {"\xE4\xB8\x96\xE7\x95\x8C", true, -1}};                        // 世界
        for (const auto &w : models[0].words)
        {
            models[0].text += w.text;
        }
        Popups::present(std::move(models));
        kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
        ctx->Yield(3);
        ctx->SetRef("##popup0");

        const ImGuiTestItemInfo world = ctx->ItemInfo("**/###w0");
        const ImGuiTestItemInfo wide = ctx->ItemInfo("**/###w2");
        IM_CHECK_NO_RET(world.ID != 0 && wide.ID != 0);
        const ImRect w0 = world.RectFull;
        const ImRect w2 = wide.RectFull;
        ctx->LogInfo("w0 %.1f,%.1f %.1fx%.1f; w2 %.1f,%.1f %.1fx%.1f", static_cast<double>(w0.Min.x),
                     static_cast<double>(w0.Min.y), static_cast<double>(w0.GetWidth()),
                     static_cast<double>(w0.GetHeight()), static_cast<double>(w2.Min.x), static_cast<double>(w2.Min.y),
                     static_cast<double>(w2.GetWidth()), static_cast<double>(w2.GetHeight()));
        // A column of four glyphs, each an em square: four times as tall as wide.
        IM_CHECK_NO_RET(std::fabs(w0.GetHeight() - 4.0f * w0.GetWidth()) <= 2.0f);
        // ワイド stands in the next column, to the LEFT, from the top.
        IM_CHECK_NO_RET(w2.Max.x <= w0.Min.x + 0.5f);
        IM_CHECK_NO_RET(std::fabs(w2.Min.y - w0.Min.y) <= 0.5f);
        // For the eye: the columns as drawn, ー turned and each glyph in its em.
        ctx->LogInfo("captured %s",
                     captureHostWindow(ctx, std::string(KaiwaUI::Text::currentCode()), "jtext_vertical_words").c_str());

        // The third glyph of ワールド is ワールド: pointing at it opens the
        // card, clicking it pins the whole word.
        const ImVec2 thirdGlyph(w0.GetCenter().x, w0.Min.y + w0.GetHeight() * 2.5f / 4.0f);
        ctx->MouseTeleportToPos(thirdGlyph);
        ctx->Yield(3);
        IM_CHECK_EQ_NO_RET(kaiwaCurrentMode.load(std::memory_order_relaxed), KaiwaMode::Lookup);
        ctx->MouseClick(ImGuiMouseButton_Left);
        ctx->Yield(3);
        IM_CHECK_NO_RET((Popups::pinned() == WordPosition{0, 0}));

        // Space: from the right column's last word, past ・, to the top of
        // the left column.
        ctx->KeyPress(ImGuiKey_Space);
        ctx->Yield(2);
        IM_CHECK_NO_RET((Popups::pinned() == WordPosition{0, 2}));

        Popups::clear();
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        ctx->MouseMoveToPos(ImVec2(1.0f, 1.0f));
        ctx->Yield(2);
    };

    // The card was drawn with its title bar at the bottom edge of the host
    // window and everything below it off the end - reported with a
    // screenshot showing "Word lookup" and one clipped line of the word.
    //
    // The cause was two coordinate spaces read as one: the card's opening
    // position came from the OCR capture region, which is a place on the
    // DISPLAY, applied inside a host window whose client area is 600x399. A
    // capture 300px down the screen opened the card 300px down the host.
    //
    // What it can and cannot catch, stated. The invariant is real and was
    // missing - the tests around it check the card's SIZE and never that it
    // fits - and it holds on every path this host compiles. But this host is
    // built without KAIWA_HAS_PADDLEOCR, so the branch that read the capture
    // region is #ifdef'd out of it, and this test would have PASSED against
    // the first of the two bugs. It catches the second, which needed no OCR:
    // the card centred itself in a viewport that was still the full-screen
    // capture overlay's size on the frame it opened, and landed clamped in
    // the corner at Pos=581,380 inside a 600x399 window.
    //
    // One test, because the windows fail the same way and the check is the
    // same check. It runs end to end - the word goes in as a snippet, the
    // pipeline looks it up, and the card is measured with real content in
    // it, which is the only state in which it can overflow.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "windows_open_aligned_to_their_host");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        const ImGuiViewport *vp = ImGui::GetMainViewport();

        // ── The word card, with its lookup actually finished ───────────
        showWordCardForTest(kWorld); // 世界
        IM_CHECK(waitForCardContent(ctx));
        ctx->Yield(4);

        ctx->SetRef("###KaiwaLensWordInfo");
        ImGuiWindow *card = ctx->GetWindowByRef("");
        IM_CHECK(card != nullptr);
        IM_CHECK(rectFitsInside("the word card", windowRect(card), hostRect(vp)));

        // The right-side section rail stays inside the card and visible.
        IM_CHECK(waitForItem(ctx, "##card_tabs/###card.tab.word"));
        const ImGuiTestItemInfo tabs = ctx->ItemInfo("##card_tabs/###card.tab.word");
        IM_CHECK(tabs.ID != 0);
        IM_CHECK(rectFitsInside("the card's tab strip", tabs.RectFull, windowRect(card)));
        IM_CHECK_GT(tabs.RectFull.Min.x, card->Pos.x + card->Size.x * 0.5f);

        // Drawn, and drawn WHERE it was measured. An item clipped away by
        // its window reports a full rectangle and an empty clipped one, so
        // the geometry above can hold for something nobody can see.
        IM_CHECK_GT(tabs.RectClipped.GetWidth(), 0.0f);
        IM_CHECK_GT(tabs.RectClipped.GetHeight(), 0.0f);

        hideWordCardForTest();
        ctx->Yield(3);
        IM_CHECK(!card->WasActive);

        // ── The update prompt, the other surface this shell draws ──────
        showPromptOverSettings(AppUpdateTestState::UpdateAvailable, "9.9.9");
        ctx->Yield(3);
        ctx->SetRef("###KaiwaLensAppUpdate");
        ImGuiWindow *prompt = ctx->GetWindowByRef("");
        IM_CHECK(prompt != nullptr);
        IM_CHECK(rectFitsInside("the update prompt", windowRect(prompt), hostRect(vp)));

        const ImGuiTestItemInfo later = ctx->ItemInfo("###update.prompt.later");
        IM_CHECK(later.ID != 0);
        IM_CHECK(rectFitsInside("the update prompt's Later button", later.RectFull, windowRect(prompt)));

        hidePrompt();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_card", "the_native_window_owns_move_and_resize");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest(kWorld); // 世界
        ctx->Yield(8);
        ctx->SetRef("###KaiwaLensWordInfo");
        ImGuiWindow *card = ctx->GetWindowByRef("");
        IM_CHECK(card != nullptr);
        IM_CHECK((card->Flags & ImGuiWindowFlags_NoMove) != 0);
        IM_CHECK((card->Flags & ImGuiWindowFlags_NoResize) != 0);
        IM_CHECK((card->Flags & ImGuiWindowFlags_NoTitleBar) != 0);
        IM_CHECK(glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_TRUE);
        IM_CHECK(glfwGetWindowAttrib(overlayWindow, GLFW_RESIZABLE) == GLFW_TRUE);
        // What GLFW's two attributes above become, read back from the system
        // (on every system since 2026-09-30; on Windows alone before).
        IM_CHECK(Kaiwa::Platform::Overlay::framed(overlayWindow));
        hideWordCardForTest();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_update", "later_dismisses_the_prompt");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showPromptOverSettings(AppUpdateTestState::UpdateAvailable, "9.9.9");
        ctx->Yield(3);
        ctx->SetRef("###KaiwaLensAppUpdate");
        ctx->ItemClick("###update.prompt.later");
        ctx->Yield(2);
        IM_CHECK(!appUpdateUiActive());
        hidePrompt();
    };
}

} // namespace

int main(int32_t argc, char **argv)
{
    RECORD_CALL();
    // Arguments: --language <code> runs the hosted KaiwaLens screens in that
    // language, the pseudo-language included (spec 024); --corpus <file>
    // points the host at another dictionary database - an empty one shows
    // the no-corpus exit below, a test corpus serves a machine with none.
    // --only <filter> runs the tests the filter names ("kaiwa_tour", or one
    // test's name, "the_reading_chapter_is_done_by_the_learner") rather than all:
    // the suite runs before a version, and one test proves one change
    // (constitution 1.2.0).
    std::string language = "en";
    std::string corpus;
    std::string only = "all";
    for (int32_t i = 1; i < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--record-hashes")
        {
            g_recordStrokeHashes = true; // spec 032 T042: rewrite the stroke playback references
        }
    }
    for (int32_t i = 1; i + 1 < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--language")
        {
            language = argv[i + 1];
        }
        else if (std::string_view(argv[i]) == "--corpus")
        {
            corpus = argv[i + 1];
        }
        else if (std::string_view(argv[i]) == "--only")
        {
            only = argv[i + 1];
        }
    }
    // A fresh user database and settings file every run (spec 026 T006).
    // The card counts a word's lookups and says "Looked up 2 times since
    // <date>" from the second one on, and the setup screen ticks the
    // licence box its owner once ticked - both read from files beside the
    // binary, so each run's captures differed from the last. The settings
    // come from the embedded defaults instead, and the user database starts
    // empty. Cleared at start rather than at exit: the host ends in
    // std::_Exit, and on Windows SQLite may still hold the file then.
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path scratch = std::filesystem::current_path() / "ui-test-state" / std::to_string(ticks);
    {
        std::error_code ec;
        std::filesystem::create_directories(scratch, ec);
        if (ec)
        {
            std::fprintf(stderr, "Cannot create isolated UI test state: %s\n", ec.message().c_str());
            return 1;
        }
    }
    KaiwaCoreConfig config;
    config.configPath = (scratch / "config.yml").string();
    config.corpusPath = corpus; // empty: the configured corpus
    config.userDataDir = (scratch / "user").string();
    kaiwaCoreInit(config);
    Log::get().configure(TraceType::console);
    Log::get().set_level(TraceSeverity::info);
    LOG_INFO("=== KaiwaLens UI tests (#376) ===\n");

    // Drafts are offered: this is where an unfinished translation gets
    // looked at.
    KaiwaUI::Text::initFrom("", {}, true);
    if (!KaiwaUI::Text::setLanguage(language))
    {
        (void)std::fprintf(stderr, "No interface language '%s' is compiled in\n", language.c_str());
        return 2;
    }
    LOG_INFO("Interface language for this run: {}\n", language);

    // The screens look up real words, which needs the real dictionary. Without
    // one every test waited out its budget and the run exited 1, the same as
    // a failing test (spec 018 FR-006, #392). Say so, and exit 77 - CTest's
    // conventional skip code, and one a person can tell apart.
    if (DictManagement::isJmDictEmpty())
    {
        (void)std::fprintf(stderr, "kaiwa_ui_tests: no corpus with JMdict at %s - nothing to test against (exit 77)\n",
                           Settings::getMainDatabasePath().c_str());
        return 77;
    }

    if (!glfwInit())
    {
        (void)std::fprintf(stderr, "glfwInit failed\n");
        return 1;
    }
    applyContextHints();
    overlayWindow = glfwCreateWindow(860, 720, "KaiwaLens UI tests", nullptr, nullptr);
    if (overlayWindow == nullptr)
    {
        // Say so. This path used to return 1 in silence, which on a CI runner
        // is indistinguishable from every other way of exiting 1 (#379).
        const char *why = nullptr;
        glfwGetError(&why);
        (void)std::fprintf(stderr, "glfwCreateWindow failed: %s\n", why != nullptr ? why : "no reason given");
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(overlayWindow);
    if (!gladLoadGL())
    {
        (void)std::fprintf(stderr, "gladLoadGL failed\n");
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(overlayWindow, true);
    ImGui_ImplOpenGL3_Init("#version 330");
    glfwSwapInterval(0); // fast mode has no business waiting on vsync

    {
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.Fonts->Clear();
        // No glyph-range list, as in kaiwa_app (spec 024, research R12).
        // As kaiwa_app loads them: FreeType, the fallback, the vertical glyphs.
        KaiwaUI::Fonts::addBundled(io.Fonts, 21.0f, JText::installVerticalFont);
        ImGui::GetStyle().FontScaleMain = 2.0f;
    }

    // As kaiwa_app starts (spec 029 research R2): the learner's theme, and the
    // warm-up that takes the Lua modules and the user database off the first
    // card's frame. In the game's host its boot test paid that, first, for
    // every test after it; here nothing would, and the first card would pay
    // it inside its budget. Synchronous: nothing may start before it.
    applyKaiwaThemeFromSettings();
    // As kaiwa_app: each card's details come with the card (card_details.hh).
    SnippetProcessor::get().setDetailsBuilder(buildCardDetails);
    try
    {
        const auto started = std::chrono::steady_clock::now();
        Grammar::ConstructionFinder().find("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\xa6"); // 食べて
        Grammar::WordAnalyzer().analyze("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");    // 食べる
        Notes::LookupLog().stats("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
        // The UniDic lattice's index, as kaiwa_app builds it at start: a
        // line that is not one word, so the scan asks for its boundaries.
        (void)Grammar::scanSegments(
            "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x82\x92\xe8\xaa\xad\xe3\x82\x80"); // 日本語を読む
        LOG_INFO("Warm-up: grammar and lookup log ready in {} ms\n",
                 std::chrono::duration_cast<MillisLL>(std::chrono::steady_clock::now() - started).count());
    }
    catch (const std::exception &e)
    {
        LOG_INFO("Warm-up skipped: {}\n", e.what());
    }

    ImGuiTestEngine *engine = ImGuiTestEngine_CreateContext();
    ImGuiTestEngineIO &testIo = ImGuiTestEngine_GetIO(engine);
    testIo.ConfigRunSpeed = ImGuiTestRunSpeed_Fast;
    testIo.ConfigVerboseLevel = ImGuiTestVerboseLevel_Info;
    testIo.ConfigVerboseLevelOnError = ImGuiTestVerboseLevel_Debug;
    testIo.ConfigLogToTTY = true; // a failing step must NAME itself in CI output
    clearFailurePictures();       // a failing test leaves its frame (spec 032 US2)
    registerTests(engine);
    ImGuiTestEngine_Start(engine, ImGui::GetCurrentContext());
    ImGuiTestEngine_QueueTests(engine, ImGuiTestGroup_Tests, only.c_str());

    // A wall clock, not a frame count: the first frames carry corpus and
    // pool loads measured in seconds. A wedged run must still END.
    const double deadline = glfwGetTime() + 300.0;
    while (!glfwWindowShouldClose(overlayWindow))
    {
        glfwPollEvents();
        KaiwaUI::Tasks::drain(); // as kaiwa_app's loop (ui_tasks.hh)
        if (g_restoreHostPending.exchange(false))
        {
            glfwSetWindowSizeLimits(overlayWindow, 640, 480, GLFW_DONT_CARE, GLFW_DONT_CARE);
            glfwSetWindowSize(overlayWindow, g_restoreHost[2], g_restoreHost[3]);
            glfwSetWindowPos(overlayWindow, g_restoreHost[0], g_restoreHost[1]);
        }

        // As kaiwa_app's loop: while Watch is on, Idle is Watch.
        holdWatch();

        // The host owns the frame, the window only draws. This is the
        // arrangement imgui_test_engine expects and the reason a window can
        // be driven by a test at all.
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // The capture popups, headless: in this host they are windows of
        // this context, whatever the mode (spec 025 R10).
        KaiwaUI::Popups::drawInCurrentWindow();

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
        {
            drawKaiwa_wordInfoWindow();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Welcome)
        {
            KaiwaUI::Welcome::draw();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch)
        {
            // The strip, in a host the size the real one would be. Watch's
            // own draw is not called here: it captures a screen region and
            // drives the OCR engine, and neither belongs in a UI test. What
            // is under test is the half that needs a font.
            ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(900, 120), ImGuiCond_Always);
            if (ImGui::Begin("##KaiwaReadingStrip", nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoMove))
            {
                g_lastStripHover = KaiwaUI::Strip::draw();
            }
            ImGui::End();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Settings)
        {
            drawKaiwa_settingsWindow();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Dictionary)
        {
            drawKaiwa_dictionaryWindow();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::GrammarAnalysis)
        {
            drawKaiwa_grammarWindow();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::AnkiDeckBrowser)
        {
            drawKaiwa_ankiDeckWindow();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::FirstRun)
        {
            drawKaiwa_firstRunWindow();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Menu)
        {
            KaiwaMenu::draw();
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Tour)
        {
            Tour::Window::draw();
        }
        else
        {
            restHost(); // Idle, and the modes with nothing to draw here
        }
        // As kaiwa_app's loop: another screen leaves the tour (FR-024).
        if (Tour::Window::open() && kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Tour)
        {
            Tour::Window::leave("other_screen");
        }
        // Mode-independent in the real shell too; drawn after the rest so
        // the prompt sits over it exactly as it does in kaiwa_app.
        drawKaiwa_appUpdatePrompt();

        ImGui::Render();
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        takeRequestedCapture(); // before the swap: the back buffer is this frame
        const bool pastDeadline = glfwGetTime() > deadline;
        takeFailureFrames(engine, pastDeadline); // the same buffer, for a test that just failed

        KaiwaUI::WatchTuning::frame();
        finishWatchScreenshot();
        glfwSwapBuffers(overlayWindow);
        ImGuiTestEngine_PostSwap(engine);
        // The capture toast is an ImGui window of its own (spec 026 T081),
        // drawn after this frame as kaiwa_app draws it.
        CaptureToast::frame();
        if (ImGuiTestEngine_IsTestQueueEmpty(engine))
        {
            break;
        }
        if (pastDeadline)
        {
            (void)std::fprintf(stderr, "UI tests: 300s deadline hit; aborting\n");
            break;
        }
        // Any mode that is not a hosted screen comes back to rest: the
        // screens' tests set theirs deliberately and put Idle back.
        // OCR_result is the capture popups' mode (kaiwa_popups/*).
        const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
        if (mode != KaiwaMode::Lookup && mode != KaiwaMode::OCR_result && mode != KaiwaMode::Watch &&
            mode != KaiwaMode::Welcome && mode != KaiwaMode::Settings && mode != KaiwaMode::Dictionary &&
            mode != KaiwaMode::GrammarAnalysis && mode != KaiwaMode::AnkiDeckBrowser && mode != KaiwaMode::FirstRun &&
            mode != KaiwaMode::Menu && mode != KaiwaMode::Tour && mode != KaiwaMode::Idle)
        {
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        }
    }

    ImGuiTestEngineResultSummary summary;
    ImGuiTestEngine_GetResultSummary(engine, &summary);
    const int32_t tested = summary.CountTested;
    const int32_t passed = summary.CountSuccess;
    const bool ok = tested > 0 && passed == tested;

    // Name the casualties BEFORE the engine dies: "2/3 passed" alone
    // sends the reader hunting (and reading the list after
    // DestroyContext read freed memory and named nobody).
    ImVector<ImGuiTest *> all;
    ImGuiTestEngine_GetTestList(engine, &all);
    for (ImGuiTest *t : all)
    {
        // Never queued is not a failure: --only runs some of them.
        if (t->Output.Status == ImGuiTestStatus_Error)
        {
            (void)std::fprintf(stderr, "UI tests: FAILED %s/%s%s\n", t->Category, t->Name,
                               pictureNote(failurePicture(t)).c_str());
        }
        else if (t->Output.Status == ImGuiTestStatus_Running || t->Output.Status == ImGuiTestStatus_Suspended)
        {
            (void)std::fprintf(stderr, "UI tests: DID NOT FINISH %s/%s%s\n", t->Category, t->Name,
                               pictureNote(failurePicture(t, "__unfinished")).c_str());
        }
        else if (t->Output.Status == ImGuiTestStatus_Queued)
        {
            // Never started: no frame is this test's.
            (void)std::fprintf(stderr, "UI tests: DID NOT FINISH %s/%s (not started)\n", t->Category, t->Name);
        }
    }

    ImGuiTestEngine_Stop(engine);
    // The capture toast has a context of its own (spec 026 T081).
    KaiwaUI::WatchTuning::shutdown();
    CaptureToast::shutdown();
    KaiwaUI::ScreenReads::shutdown();
    KaiwaUI::Tasks::shutdown();
    if (SnippetProcessor::exists())
    {
        SnippetProcessor::get().stop();
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    ImGuiTestEngine_DestroyContext(engine); // after the imgui context, per its docs
    glfwDestroyWindow(overlayWindow);
    glfwTerminate();

    std::printf("UI tests: %d/%d passed\n", passed, tested);

    // Skips (spec 026 T047): named, and a failure where none is allowed.
    bool skipsAllowed = true;
    {
        std::lock_guard lock(g_skipMutex);
        if (!g_skips.empty())
        {
            std::printf("UI tests: %zu skipped\n", g_skips.size());
            for (const auto &skip : g_skips)
            {
                std::printf("  skipped: %s\n", skip.c_str());
            }
#ifdef _WIN32
            skipsAllowed = false;
            std::printf("UI tests: FAILED - no test may skip on Windows\n");
#else
            // NOLINTNEXTLINE(concurrency-mt-unsafe) the program never writes its environment
            const char *complete = std::getenv("KAIWA_UI_PORT_COMPLETE");
            if (complete != nullptr && std::string_view(complete) == "1")
            {
                skipsAllowed = false;
                std::printf("UI tests: FAILED - KAIWA_UI_PORT_COMPLETE=1 allows no skips\n");
            }
#endif
        }
    }
    // Same exit discipline as the game: detached engine threads must not
    // hold the corpse in memory. _Exit flushes nothing, and stdout to a file
    // or pipe is block-buffered on Linux: the summary above was lost there.
    (void)std::fflush(stdout);
    (void)std::fflush(stderr);
    std::_Exit(ok && skipsAllowed ? 0 : 1);
}
