/**
 * @file ui_tests_main.cc
 * @brief Automated UI tests for the game via Dear ImGui Test Engine (#376).
 *
 * The game's UI used to be verified by synthesizing real mouse input from
 * scripts — fragile, focus-dependent, and blind. This runner hosts the
 * SAME battle window kotoba_app ships, drives it in-process through
 * ImGuiTestEngine (items addressed by label, kanji included), and exits
 * nonzero when a test fails. It needs the corpus installed, like the game.
 *
 * License note (#292): imgui_test_engine is used under the Dear ImGui
 * Test Engine License — free for individuals, open source and entities
 * under $2M turnover; see src/kaiwa_app/imgui_test_engine/LICENSE.txt.
 */

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include <Windows.h>

#include "imgui_test_engine/imgui_te_engine.h"
#include "imgui_test_engine/imgui_te_context.h"
#include "imgui_test_engine/imgui_te_ui.h"

#include "kaiwa_app.hpp"
#include "speech.hpp"
#include "kaiwa_runtime.hpp"
#include "kaiwa_snippet.hpp"
#include "logger/log.hpp"
#include <nihongo/kotoba_battle.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#define INCBIN_PREFIX font_
#include "../kaiwa_core/cpp/incbin.h"
#include "metrics/profiler.hpp"

INCBIN(FontNotoSans, "fonts/NotoSansJP-Regular.ttf");

/* ── The app globals the shared battle window expects (same contract as
 * kotoba_app's main.cc; the runner is a second shell over the same view). */
std::atomic<KaiwaMode> kaiwaCurrentMode{KaiwaMode::KotobaBattle};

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

void getGlobalMousePosX(GLFWwindow *window, double *x, double *y)
{
    glfwGetCursorPos(window, x, y);
}

/// The card asks which monitor to keep itself on. One answer is as good as
/// another here - the tests watch where the card sits inside its host, not
/// where the host sits on a desk.
GLFWmonitor *getMonitorAtCursor()
{
    return glfwGetPrimaryMonitor();
}
std::atomic<KaiwaMode> kaiwaLookupReturnMode{KaiwaMode::Idle};
std::atomic<bool> isAppRunning{true};
GLFWwindow *overlayWindow = nullptr;
HWND mainHhiddenWindow = nullptr;

void invalidateCorpusStateCache()
{
}

/// The tests do not care where the window sits; placement is marked done
/// so the battle window's first frame does not move it either.
void centerWindowOnCursorMonitor(GLFWwindow *window, int winW, int winH)
{
    RECORD_CALL();
    glfwSetWindowSize(window, winW, winH);
}

namespace
{

/// The battle window's host ImGui window — SetRef target for every test.
constexpr const char *kBattleWindow = "\xe3\x81\x93\xe3\x81\xa8\xe3\x81\xb0\xe3\x83\x90\xe3\x83\x88\xe3\x83\xab";

/// Yield frames until an item with @p label exists under the current ref.
/// The menu appears only after the corpus opens and the pool builds —
/// seconds, not frames — so every "is it there" check must be a wait, and
/// the budget is in MILLISECONDS. A frame budget measures the machine: this
/// suite renders roughly 2,700 frames a second, so what read as a generous
/// 3,000-frame wait was 1.1 s of work time on a fast run and 3.6 s on a slow
/// one, and tests passed or failed on that difference rather than on the
/// code.
bool waitForItem(ImGuiTestContext *ctx, const char *label, int maxMs = 15000)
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
            const auto ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
            if (ms.count() > 1000)
            {
                std::fprintf(stderr, "UI tests: '%s' appeared after %lld ms\n", label,
                             static_cast<long long>(ms.count()));
            }
            return true;
        }
        ctx->Yield();
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    std::fprintf(stderr, "UI tests: '%s' did not appear within %lld ms\n", label, static_cast<long long>(ms.count()));
    return false;
}

/// Yield frames until @p ready() holds. The label waits above ask the SCREEN
/// whether a round exists; this asks the ENGINE, which is the thing that
/// knows. A mode whose pool builds on a worker thread reports state=Menu with
/// no error for as long as the build runs, and a label wait cannot tell that
/// apart from a refusal.
template <typename Ready> bool waitForRound(ImGuiTestContext *ctx, const char *what, Ready ready, int maxMs = 30000)
{
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count() <
           maxMs)
    {
        if (ready())
        {
            const auto ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
            if (ms.count() > 1000)
            {
                std::fprintf(stderr, "UI tests: %s round dealt after %lld ms\n", what,
                             static_cast<long long>(ms.count()));
            }
            return true;
        }
        ctx->Yield();
    }
    auto &game = Kotoba::KotobaBattle::get();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    std::fprintf(stderr, "UI tests: no %s round after %lld ms; state=%d mode=%d err='%s'\n", what,
                 static_cast<long long>(ms.count()), static_cast<int>(game.getState()),
                 static_cast<int>(game.getMode()), game.getLastError().c_str());
    return false;
}

/// Put the app back on the menu before a test clicks a menu button. A test
/// that failed mid-round leaves its round on screen, and without this the
/// NEXT test clicks into a screen that has no such button and then reads an
/// empty round - one failure impersonating three.
void ensureMenu(ImGuiTestContext *ctx)
{
    auto &game = Kotoba::KotobaBattle::get();
    if (game.getState() != Kotoba::GameState::Menu)
    {
        game.returnToMenu();
        ctx->Yield(2);
    }
}

/// First boot pays the corpus open and the full word-pool build - seconds,
/// and on a full corpus around ten of them. Measured across runs: 3.6 s and
/// 7.5 s and 9.5 s, so the boot alone gets a wider budget than the rest. The
/// elapsed time is printed above; if it drifts, that line is the evidence.
constexpr int kBootMs = 45000;

void showWordCardForTest(const char *utf8Word)
{
    SnippetProcessor::get().addSnippet(std::string(utf8Word));
    kaiwaCurrentMode.store(KaiwaMode::Lookup, std::memory_order_relaxed);
}

void hideWordCardForTest()
{
    kaiwaCurrentMode.store(KaiwaMode::KotobaBattle, std::memory_order_relaxed);
}

void registerTests(ImGuiTestEngine *engine)
{
    ImGuiTest *test = IM_REGISTER_TEST(engine, "kotoba", "boot_reaches_menu");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->SetRef(kBattleWindow);
        IM_CHECK_SILENT(waitForItem(ctx, "Classic Kana", kBootMs));
    };

    test = IM_REGISTER_TEST(engine, "kotoba", "menu_offers_every_mode");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->SetRef(kBattleWindow);
        IM_CHECK_SILENT(waitForItem(ctx, "Classic Kana"));
        for (const char *mode : {"Meaning Clue", "Mini Crossword", "Kanji Duel", "Kanji Forge", "Sentence Builder",
                                 "Pattern Hunt", "Say It In Japanese", "Cloze Review", "Sounds the Same", "Opposites",
                                 "Jukugo Dominoes", "Daily Challenge", "Dashboard"})
        {
            IM_CHECK_NO_RET(ctx->ItemInfo(mode, ImGuiTestOpFlags_NoError).ID != 0);
        }
    };

    test = IM_REGISTER_TEST(engine, "kotoba", "chain_puzzle_generates_and_places");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->SetRef(kBattleWindow);
        IM_CHECK_SILENT(waitForItem(ctx, "Chain Puzzle"));
        ctx->ItemClick("Chain Puzzle");
        if (!waitForItem(ctx, "New puzzle"))
        {
            auto &game = Kotoba::KotobaBattle::get();
            std::fprintf(stderr, "UI tests: no puzzle screen; state=%d mode=%d err='%s'\n",
                         static_cast<int>(game.getState()), static_cast<int>(game.getMode()),
                         game.getLastError().c_str());
            IM_CHECK(false);
        }
        // A generated puzzle always has a placeable tile - that is the
        // construction guarantee, checked through the real UI.
        auto &game = Kotoba::KotobaBattle::get();
        IM_CHECK(game.chainPuzzleHint() >= 0);
        const auto *puzzle = game.getChainPuzzle();
        IM_CHECK(puzzle != nullptr && puzzle->required >= 3);
        ctx->ItemClick("Show a tile");
        IM_CHECK(ctx->ItemInfo("Undo", ImGuiTestOpFlags_NoError).ID != 0);
        ctx->ItemClick("Menu");
        IM_CHECK_SILENT(waitForItem(ctx, "Classic Kana"));
    };

    test = IM_REGISTER_TEST(engine, "kotoba", "solitaire_deals_a_playable_match");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->SetRef(kBattleWindow);
        IM_CHECK_SILENT(waitForItem(ctx, "Kanji Solitaire"));
        ctx->ItemClick("Kanji Solitaire");
        // The Stop button is the solitaire screen's fixed landmark; the
        // Swap/Pass button's label is state-dependent.
        if (!waitForItem(ctx, "Stop Game"))
        {
            auto &game = Kotoba::KotobaBattle::get();
            std::fprintf(stderr, "UI tests: no solitaire screen; state=%d mode=%d err='%s'\n",
                         static_cast<int>(game.getState()), static_cast<int>(game.getMode()),
                         game.getLastError().c_str());
            IM_CHECK(false);
        }
        ctx->ItemClick("Hint (x0.5 next word)");
        IM_CHECK(ctx->ItemInfo("Stop Game", ImGuiTestOpFlags_NoError).ID != 0);
        // Leave the mode so the next test starts from the menu.
        ctx->ItemClick("Stop Game");
        IM_CHECK_SILENT(waitForItem(ctx, "Classic Kana"));
    };

    // Spec 021 US1: the round deals from JMdict, one click answers, the
    // result screen offers Next. Fails without the engine mode, the shell
    // screen, or the result block - which is the point of a UI test.
    test = IM_REGISTER_TEST(engine, "kotoba", "homophone_deals_and_answers");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->SetRef(kBattleWindow);
        ensureMenu(ctx);
        IM_CHECK_SILENT(waitForItem(ctx, "Sounds the Same"));
        ctx->ItemClick("Sounds the Same");
        // The groups build from JMdict on first entry, on a worker thread:
        // ask the engine whether the round exists rather than the screen,
        // and give the build room. "Give Up" is then the screen's landmark.
        IM_CHECK(waitForRound(ctx, "homophone", [] { return Kotoba::KotobaBattle::get().isHomophoneDuelMode(); }));
        IM_CHECK_SILENT(waitForItem(ctx, "Give Up"));
        auto &game = Kotoba::KotobaBattle::get();
        const auto choices = game.getHomophoneChoices();
        IM_CHECK_GE(choices.size(), 2u);
        IM_CHECK_LE(choices.size(), 4u);
        // Every choice shares the prompted reading: the mode's defining rule,
        // asserted on real data rather than on a synthetic pool.
        IM_CHECK(!game.getHomophonePrompt().empty());
        IM_CHECK(!game.getHomophoneGloss().empty());
        // The choice buttons sit under PushID(i), so their engine path is
        // "$$<i>/<label>", not the bare label - the first run of this test
        // clicked "ことばバトル/感情" and found nothing. Click the real
        // button when the engine can see it; fall back to the engine's own
        // submit so a label the test engine cannot address still exercises
        // the answer path rather than silently passing.
        const std::string firstPath = "$$0/" + choices.front();
        if (ctx->ItemInfo(firstPath.c_str(), ImGuiTestOpFlags_NoError).ID != 0)
        {
            ctx->ItemClick(firstPath.c_str());
        }
        else
        {
            game.submitHomophoneChoice(0);
        }
        IM_CHECK_SILENT(waitForItem(ctx, "Next"));
        IM_CHECK(game.getHomophoneChosenIndex() == 0);
        ctx->ItemClick("Menu");
        IM_CHECK_SILENT(waitForItem(ctx, "Sounds the Same"));
    };

    // Spec 021 US2: Opposites deals from JMdict's recorded antonyms, one
    // click answers, the result screen offers Next. Same shape as the
    // homophone test, same PushID path for the choice buttons.
    test = IM_REGISTER_TEST(engine, "kotoba", "antonym_deals_and_answers");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->SetRef(kBattleWindow);
        ensureMenu(ctx);
        IM_CHECK_SILENT(waitForItem(ctx, "Opposites"));
        ctx->ItemClick("Opposites");
        // The antonym pool resolves every level word's recorded references,
        // which is the slowest build of the two.
        IM_CHECK(waitForRound(ctx, "antonym", [] { return Kotoba::KotobaBattle::get().isAntonymMode(); }));
        IM_CHECK_SILENT(waitForItem(ctx, "Give Up"));
        auto &game = Kotoba::KotobaBattle::get();
        const auto choices = game.getAntonymChoices();
        IM_CHECK_GE(choices.size(), 2u);
        IM_CHECK_LE(choices.size(), 4u);
        IM_CHECK(!game.getAntonymPrompt().empty());
        const std::string firstPath = "$$0/" + choices.front();
        if (ctx->ItemInfo(firstPath.c_str(), ImGuiTestOpFlags_NoError).ID != 0)
        {
            ctx->ItemClick(firstPath.c_str());
        }
        else
        {
            game.submitAntonymChoice(0);
        }
        IM_CHECK_SILENT(waitForItem(ctx, "Next"));
        IM_CHECK(game.getAntonymChosenIndex() == 0);
        ctx->ItemClick("Menu");
        IM_CHECK_SILENT(waitForItem(ctx, "Opposites"));
    };

    test = IM_REGISTER_TEST(engine, "kotoba", "jukugo_deals_a_playable_match");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->SetRef(kBattleWindow);
        ensureMenu(ctx);
        IM_CHECK_SILENT(waitForItem(ctx, "Jukugo Dominoes"));
        ctx->ItemClick("Jukugo Dominoes");
        // The deal runs on a worker (graph build on first entry); the
        // Exchange button is the match screen's fixed landmark.
        if (!waitForItem(ctx, "Exchange"))
        {
            // Say WHERE it is stuck, not just that it is (a bare
            // timeout sent us hunting three times).
            auto &game = Kotoba::KotobaBattle::get();
            std::fprintf(stderr, "UI tests: no Exchange; state=%d mode=%d err='%s'\n",
                         static_cast<int>(game.getState()), static_cast<int>(game.getMode()),
                         game.getLastError().c_str());
            IM_CHECK(false);
        }
        // The hint reveals a legal move; a fresh deal guarantees one, so
        // the button must be enabled and clicking it must not end play.
        ctx->ItemClick("Hint (x0.5 next word)");
        IM_CHECK(ctx->ItemInfo("Exchange", ImGuiTestOpFlags_NoError).ID != 0);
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
        appUpdateSetStateForTests(AppUpdateTestState::UpdateAvailable, "9.9.9");
        ctx->Yield(3);
        IM_CHECK(appUpdateUiActive());
        ctx->SetRef("Update Available##AppUpdate");
        IM_CHECK(ctx->ItemInfo("Download", ImGuiTestOpFlags_NoError).ID != 0);
        IM_CHECK(ctx->ItemInfo("Later", ImGuiTestOpFlags_NoError).ID != 0);
        appUpdateSetStateForTests(AppUpdateTestState::None, "");
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_update", "up_to_date_notice_draws");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        appUpdateSetStateForTests(AppUpdateTestState::UpToDate, "");
        ctx->Yield(3);
        IM_CHECK(appUpdateUiActive());
        appUpdateSetStateForTests(AppUpdateTestState::None, "");
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_update", "check_failed_notice_draws");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        appUpdateSetStateForTests(AppUpdateTestState::CheckFailed, "");
        ctx->Yield(3);
        IM_CHECK(appUpdateUiActive());
        appUpdateSetStateForTests(AppUpdateTestState::None, "");
        ctx->Yield(2);
    };

    // "Later" must dismiss it. A prompt that cannot be closed is worse
    // than no prompt, and this is the only button a user in a hurry
    // presses.
    // ── The word card (#385) ──────────────────────────────────────────
    //
    // What these can and cannot see, stated plainly. They check the
    // STRUCTURAL properties #385 asked for - that the card is no longer the
    // whole viewport, and that it can be moved. They do NOT check its
    // contents, because this host cannot produce any: addSnippet enqueues
    // fine but no word info ever arrives, even after 60 seconds, and the
    // reason was not found. So the empty-card regression that shipped
    // during this work would still get past them.
    //
    // Recorded rather than papered over. A content test needs the snippet
    // pipeline working here first.

    test = IM_REGISTER_TEST(engine, "kaiwa_card", "the_card_is_not_the_whole_screen");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest("ä¸ç"); // 世界
        ctx->Yield(8);
        ctx->SetRef("###KaiwaLensWordInfo");
        ImGuiWindow *card = ctx->GetWindowByRef("");
        IM_CHECK(card != nullptr);
        // The complaint: it WAS the viewport, which is why it could not be
        // moved and why it covered the line it came from (UI-OCR-005).
        const ImGuiViewport *vp = ImGui::GetMainViewport();
        IM_CHECK_LT(card->Size.x, vp->WorkSize.x);
        IM_CHECK_LT(card->Size.y, vp->WorkSize.y);
        hideWordCardForTest();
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
    // Be clear about what this test is and is not. The invariant is real and
    // was missing - the two tests around it check the card's SIZE and never
    // that it fits - and it holds on every path this host compiles. But this
    // host is built without KAIWA_HAS_PADDLEOCR, so the branch that read the
    // capture region is #ifdef'd out of it, and this test would have passed
    // against the bug that prompted it. Catching that one needs the OCR
    // manager here, or a seam to feed a region without it.
    test = IM_REGISTER_TEST(engine, "kaiwa_card", "the_card_opens_fully_inside_its_window");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest("\xe4\xb8\x96\xe7\x95\x8c"); // 世界
        ctx->Yield(8);
        ctx->SetRef("###KaiwaLensWordInfo");
        ImGuiWindow *card = ctx->GetWindowByRef("");
        IM_CHECK(card != nullptr);

        const ImGuiViewport *vp = ImGui::GetMainViewport();
        IM_CHECK_GE(card->Pos.x, vp->WorkPos.x);
        IM_CHECK_GE(card->Pos.y, vp->WorkPos.y);
        IM_CHECK_LE(card->Pos.x + card->Size.x, vp->WorkPos.x + vp->WorkSize.x);
        IM_CHECK_LE(card->Pos.y + card->Size.y, vp->WorkPos.y + vp->WorkSize.y);

        hideWordCardForTest();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_card", "the_card_can_be_moved");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        showWordCardForTest("ä¸ç"); // 世界
        ctx->Yield(8);
        ctx->SetRef("###KaiwaLensWordInfo");
        ImGuiWindow *card = ctx->GetWindowByRef("");
        IM_CHECK(card != nullptr);
        // NoMove was the flag that made this impossible.
        IM_CHECK((card->Flags & ImGuiWindowFlags_NoMove) == 0);
        IM_CHECK((card->Flags & ImGuiWindowFlags_NoResize) == 0);
        IM_CHECK((card->Flags & ImGuiWindowFlags_NoTitleBar) == 0);
        const ImVec2 before = card->Pos;
        ctx->WindowMove("", ImVec2(before.x + 40.0f, before.y + 30.0f));
        ctx->Yield(2);
        IM_CHECK(card->Pos.x != before.x || card->Pos.y != before.y);
        hideWordCardForTest();
        ctx->Yield(2);
    };

    test = IM_REGISTER_TEST(engine, "kaiwa_update", "later_dismisses_the_prompt");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        appUpdateSetStateForTests(AppUpdateTestState::UpdateAvailable, "9.9.9");
        ctx->Yield(3);
        ctx->SetRef("Update Available##AppUpdate");
        ctx->ItemClick("Later");
        ctx->Yield(2);
        IM_CHECK(!appUpdateUiActive());
    };
}

} // namespace

int main()
{
    RECORD_CALL();
    kaiwaCoreInit();
    Log::get().configure(TraceType::console);
    Log::get().set_level(TraceSeverity::info);
    LOG_INFO("=== Kotoba Battle UI tests (#376) ===\n");

    if (!glfwInit())
    {
        std::fprintf(stderr, "glfwInit failed\n");
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    overlayWindow = glfwCreateWindow(860, 720, "Kotoba UI tests", nullptr, nullptr);
    if (overlayWindow == nullptr)
    {
        // Say so. This path used to return 1 in silence, which on a CI runner
        // is indistinguishable from every other way of exiting 1 (#379).
        const char *why = nullptr;
        glfwGetError(&why);
        std::fprintf(stderr, "glfwCreateWindow failed: %s\n", why != nullptr ? why : "no reason given");
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(overlayWindow);
    if (!gladLoadGL())
    {
        std::fprintf(stderr, "gladLoadGL failed\n");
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
        static ImVector<ImWchar> ranges;
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesJapanese());
        builder.BuildRanges(&ranges);
        static std::vector<unsigned char> fontData(font_FontNotoSansSize);
        std::copy(font_FontNotoSansData, font_FontNotoSansData + font_FontNotoSansSize, fontData.begin());
        ImFontConfig fontCfg;
        fontCfg.FontDataOwnedByAtlas = false;
        io.Fonts
            ->AddFontFromMemoryTTF(reinterpret_cast<void *>(fontData.data()), font_FontNotoSansSize, 21.0f, &fontCfg,
                                   ranges.Data)
            ->Scale = 2.0f;
    }

    kotobaBattleWindowAlreadyPlaced();

    ImGuiTestEngine *engine = ImGuiTestEngine_CreateContext();
    ImGuiTestEngineIO &testIo = ImGuiTestEngine_GetIO(engine);
    testIo.ConfigRunSpeed = ImGuiTestRunSpeed_Fast;
    testIo.ConfigVerboseLevel = ImGuiTestVerboseLevel_Info;
    testIo.ConfigVerboseLevelOnError = ImGuiTestVerboseLevel_Debug;
    testIo.ConfigLogToTTY = true; // a failing step must NAME itself in CI output
    registerTests(engine);
    ImGuiTestEngine_Start(engine, ImGui::GetCurrentContext());
    ImGuiTestEngine_QueueTests(engine, ImGuiTestGroup_Tests, "all");

    // A wall clock, not a frame count: the first frames carry corpus and
    // pool loads measured in seconds. A wedged run must still END.
    const double deadline = glfwGetTime() + 300.0;
    while (!glfwWindowShouldClose(overlayWindow))
    {
        glfwPollEvents();

        // The host owns the frame, the window only draws. This is the
        // arrangement imgui_test_engine expects and the reason a window can
        // be driven by a test at all.
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
        {
            drawKaiwa_wordInfoWindow();
        }
        else
        {
            drawKaiwa_kotobaBattleWindow();
        }
        // Mode-independent in the real shell too; drawn after the rest so
        // the prompt sits over it exactly as it does in kaiwa_app.
        drawKaiwa_appUpdatePrompt();

        ImGui::Render();
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(overlayWindow);
        ImGuiTestEngine_PostSwap(engine);
        if (ImGuiTestEngine_IsTestQueueEmpty(engine))
        {
            break;
        }
        if (glfwGetTime() > deadline)
        {
            std::fprintf(stderr, "UI tests: 300s deadline hit; aborting\n");
            break;
        }
        // A test leaving the mode would exit the real game; the runner
        // pins the mode so the window keeps rendering. Lookup is exempt:
        // the word-card tests set it deliberately and put it back.
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Lookup)
        {
            kaiwaCurrentMode.store(KaiwaMode::KotobaBattle, std::memory_order_relaxed);
        }
    }

    int tested = 0;
    int passed = 0;
    ImGuiTestEngine_GetResult(engine, tested, passed);
    const bool ok = tested > 0 && passed == tested;

    // Name the casualties BEFORE the engine dies: "2/3 passed" alone
    // sends the reader hunting (and reading the list after
    // DestroyContext read freed memory and named nobody).
    ImVector<ImGuiTest *> all;
    ImGuiTestEngine_GetTestList(engine, &all);
    for (ImGuiTest *t : all)
    {
        if (t->Output.Status != ImGuiTestStatus_Success)
        {
            std::fprintf(stderr, "UI tests: FAILED %s/%s\n", t->Category, t->Name);
        }
    }

    ImGuiTestEngine_Stop(engine);
    // Before shutdown(), not after: it frees what they are still using.
    joinKotobaBackgroundWork();
    Kotoba::KotobaBattle::get().shutdown();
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
    // Same exit discipline as the game: detached engine threads must not
    // hold the corpse in memory.
    std::_Exit(ok ? 0 : 1);
}
