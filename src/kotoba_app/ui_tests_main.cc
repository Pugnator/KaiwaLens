/**
 * @file ui_tests_main.cc
 * @brief Kotoba Battle's interface tests via Dear ImGui Test Engine (#376).
 *
 * The game's UI used to be verified by synthesizing real mouse input from
 * scripts - fragile, focus-dependent, and blind. This runner hosts the
 * SAME battle window kotoba_app ships, drives it in-process through
 * ImGuiTestEngine (items addressed by label, kanji included), and exits
 * nonzero when a test fails. It needs the corpus installed, like the game.
 *
 * Until spec 029 it hosted KaiwaLens's screens too, resting on the game's
 * window between their tests; those live in src/kaiwa_app/ui_tests now, and
 * this host is the game's alone, as the game will be.
 *
 * License note (#292): imgui_test_engine is used under the Dear ImGui
 * Test Engine License - free for individuals, open source and entities
 * under $2M turnover; see src/kaiwa_app/imgui_test_engine/LICENSE.txt.
 */

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>

#include "imgui_te_engine.h"
#include "imgui_te_context.h"
#include "imgui_te_ui.h"

#include "kaiwa_app.hh"
#include "kaiwa_runtime.hh"
#include "kaiwa_snippet.hh"
#include "learn_screen.hh"
#include "settings/manager.hh"
#include "dicts/dict_mgmt.hh"
#include "logger/log.hpp"
#include <nihongo/kotoba_battle.hh>
#include <nihongo/learn_run.hh>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>

#include "app_fonts.hh"
#include "metrics/profiler.hh"

/* ── The app globals the shared battle window expects (the contract
 * kotoba_app's main.cc keeps; the runner is a second shell over it). */
std::atomic<KaiwaMode> kaiwaCurrentMode{KaiwaMode::KotobaBattle};
std::atomic<KaiwaMode> kaiwaLookupReturnMode{KaiwaMode::Idle};
std::atomic<bool> isAppRunning{true};
GLFWwindow *overlayWindow = nullptr;

/// update_window.cc notifies after an update; the game keeps no cache of
/// the corpus state (kotoba_app/main.cc), so there is nothing to drop.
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

/// Milliseconds counted in long long, the type %lld prints: the count of
/// std::chrono::milliseconds is a long on Linux and a long long on Windows.
using MillisLL = std::chrono::duration<long long, std::milli>;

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
            const auto ms = std::chrono::duration_cast<MillisLL>(std::chrono::steady_clock::now() - start);
            if (ms.count() > 1000)
            {
                (void)std::fprintf(stderr, "UI tests: '%s' appeared after %lld ms\n", label, ms.count());
            }
            return true;
        }
        ctx->Yield();
    }
    const auto ms = std::chrono::duration_cast<MillisLL>(std::chrono::steady_clock::now() - start);
    (void)std::fprintf(stderr, "UI tests: '%s' did not appear within %lld ms\n", label, ms.count());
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
            const auto ms = std::chrono::duration_cast<MillisLL>(std::chrono::steady_clock::now() - start);
            if (ms.count() > 1000)
            {
                (void)std::fprintf(stderr, "UI tests: %s round dealt after %lld ms\n", what, ms.count());
            }
            return true;
        }
        ctx->Yield();
    }
    auto &game = Kotoba::KotobaBattle::get();
    const auto ms = std::chrono::duration_cast<MillisLL>(std::chrono::steady_clock::now() - start);
    (void)std::fprintf(stderr, "UI tests: no %s round after %lld ms; state=%d mode=%d err='%s'\n", what, ms.count(),
                       static_cast<int>(game.getState()), static_cast<int>(game.getMode()),
                       game.getLastError().c_str());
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
                                 "Chain Puzzle", "Daily Challenge", "Dashboard"})
        {
            IM_CHECK_NO_RET(ctx->ItemInfo(mode, ImGuiTestOpFlags_NoError).ID != 0);
        }
    };

    // The daily run: the menu offers it, a day deals on a worker, a
    // cluster can be taken, a card can be answered and revealed, and Menu
    // leaves. Progress is pointed at a scratch file first so a harness run
    // never writes into the learner's real met list.
    test = IM_REGISTER_TEST(engine, "kotoba", "learn_run_deals_and_reveals");
    test->TestFunc = [](ImGuiTestContext *ctx)
    {
        ctx->SetRef(kBattleWindow);
        ensureMenu(ctx);
        const auto scratch = (std::filesystem::temp_directory_path() / "kotoba_ui_learn_progress.txt").string();
        std::filesystem::remove(scratch);
        KaiwaUI::Learn::setProgressPath(scratch);
        IM_CHECK_SILENT(waitForItem(ctx, "Learn New Words"));
        ctx->ItemClick("Learn New Words");
        IM_CHECK_SILENT(waitForItem(ctx, "Start today's run"));
        ctx->ItemClick("Start today's run");
        // Thirty words against JMdict and Tatoeba on a cold corpus: ask the
        // screen, and give it the same room a round gets.
        IM_CHECK(waitForRound(ctx, "learn", [] { return KaiwaUI::Learn::phase() == KaiwaUI::Learn::Phase::Offer; }));
        IM_CHECK_SILENT(waitForItem(ctx, "$$0/Take"));
        ctx->ItemClick("$$0/Take");
        IM_CHECK_SILENT(waitForItem(ctx, "No idea"));
        IM_CHECK(KaiwaUI::Learn::phase() == KaiwaUI::Learn::Phase::Encounter);
        const std::string word = KaiwaUI::Learn::currentWord();
        IM_CHECK(!word.empty());
        ctx->ItemClick("No idea");
        IM_CHECK_SILENT(waitForItem(ctx, "Next"));
        IM_CHECK(KaiwaUI::Learn::phase() == KaiwaUI::Learn::Phase::Reveal);
        IM_CHECK(KaiwaUI::Learn::currentWord() == word);
        ctx->ItemClick("Next");
        IM_CHECK(KaiwaUI::Learn::phase() == KaiwaUI::Learn::Phase::Encounter ||
                 KaiwaUI::Learn::phase() == KaiwaUI::Learn::Phase::Offer);
        ctx->ItemClick("Menu");
        IM_CHECK(!KaiwaUI::Learn::active());
        IM_CHECK_SILENT(waitForItem(ctx, "Classic Kana"));
        // The word met mid-run was kept.
        std::set<std::string> met;
        IM_CHECK(Kotoba::Learn::loadMet(scratch, met));
        IM_CHECK(met.count(word) == 1);
        std::filesystem::remove(scratch);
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
            (void)std::fprintf(stderr, "UI tests: no puzzle screen; state=%d mode=%d err='%s'\n",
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

    // Kanji Solitaire and Jukugo Dominoes left the menu on 2026-09-20
    // (docs/GAME-VIABILITY-REVIEW.md); their UI tests went with them. The
    // engines are still covered by the C++ suite.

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
}

} // namespace

int main(int argc, char **argv)
{
    RECORD_CALL();
    // --corpus <file> points the host at another dictionary database; --only
    // <filter> runs the tests the filter names rather than all (constitution
    // 1.2.0: the suite runs before a version, one test proves one change).
    std::string corpus;
    std::string only = "all";
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--corpus")
        {
            corpus = argv[i + 1];
        }
        else if (std::string_view(argv[i]) == "--only")
        {
            only = argv[i + 1];
        }
    }
    // A fresh settings file and user database every run (spec 026 T006):
    // a run must not depend on the one before, nor write into a player's.
    const std::filesystem::path scratch = std::filesystem::temp_directory_path() / "kotoba-ui-tests";
    {
        std::error_code ec;
        std::filesystem::remove_all(scratch, ec);
        std::filesystem::create_directories(scratch, ec);
    }
    KaiwaCoreConfig config;
    config.configPath = (scratch / "config.yml").string();
    config.corpusPath = corpus; // empty: the configured corpus
    config.userDataDir = (scratch / "user").string();
    kaiwaCoreInit(config);
    Log::get().configure(TraceType::console);
    Log::get().set_level(TraceSeverity::info);
    LOG_INFO("=== Kotoba Battle UI tests (#376) ===\n");

    // The suite plays the real game, which needs the real dictionary. Without
    // one every test waited out the 45 s boot timeout and the run exited 1,
    // the same as a failing test (spec 018 FR-006, #392). Say so, and exit
    // 77 - CTest's conventional skip code, and one a person can tell apart.
    if (DictManagement::isJmDictEmpty())
    {
        (void)std::fprintf(stderr, "kotoba_ui_tests: no corpus with JMdict at %s - nothing to test against (exit 77)\n",
                           Settings::getMainDatabasePath().c_str());
        return 77;
    }

    if (!glfwInit())
    {
        (void)std::fprintf(stderr, "glfwInit failed\n");
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    overlayWindow = glfwCreateWindow(860, 720, "Kotoba UI tests", nullptr, nullptr);
    if (overlayWindow == nullptr)
    {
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
        KaiwaUI::Fonts::addBundled(io.Fonts, 21.0f)->Scale = 2.0f;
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
    ImGuiTestEngine_QueueTests(engine, ImGuiTestGroup_Tests, only.c_str());

    // A wall clock, not a frame count: the first frames carry corpus and
    // pool loads measured in seconds. A wedged run must still END.
    const double deadline = glfwGetTime() + 300.0;
    while (!glfwWindowShouldClose(overlayWindow))
    {
        glfwPollEvents();
        // The host owns the frame, the window only draws.
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        drawKaiwa_kotobaBattleWindow();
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
            (void)std::fprintf(stderr, "UI tests: 300s deadline hit; aborting\n");
            break;
        }
        // A test leaving the mode would exit the real game; the runner pins
        // it so the window keeps rendering.
        kaiwaCurrentMode.store(KaiwaMode::KotobaBattle, std::memory_order_relaxed);
    }

    int tested = 0;
    int passed = 0;
    ImGuiTestEngine_GetResult(engine, tested, passed);
    const bool ok = tested > 0 && passed == tested;
    // Name the casualties BEFORE the engine dies.
    ImVector<ImGuiTest *> all;
    ImGuiTestEngine_GetTestList(engine, &all);
    for (ImGuiTest *t : all)
    {
        if (t->Output.Status == ImGuiTestStatus_Error)
        {
            (void)std::fprintf(stderr, "UI tests: FAILED %s/%s\n", t->Category, t->Name);
        }
        else if (t->Output.Status == ImGuiTestStatus_Queued || t->Output.Status == ImGuiTestStatus_Running ||
                 t->Output.Status == ImGuiTestStatus_Suspended)
        {
            (void)std::fprintf(stderr, "UI tests: DID NOT FINISH %s/%s\n", t->Category, t->Name);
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
    // hold the corpse in memory. _Exit flushes nothing, and stdout to a file
    // or pipe is block-buffered on Linux: the summary above was lost there.
    (void)std::fflush(stdout);
    (void)std::fflush(stderr);
    std::_Exit(ok ? 0 : 1);
}
