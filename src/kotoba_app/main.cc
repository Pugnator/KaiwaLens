/**
 * @file main.cc
 * @brief Kotoba Battle as its own application (#360 phase 1).
 *
 * The game engine has always been UI-free core; this shell gives it a
 * process of its own — a plain decorated window hosting the battle UI,
 * with none of the OCR pipeline linked in. The battle window, stroke
 * widget and lookup pipeline are the SAME source files kaiwa_app
 * compiles; this file only supplies the app globals they expect
 * (overlayWindow, kaiwaCurrentMode) and a first-run screen that downloads
 * the prepared corpus into this install's own db/ directory.
 *
 * It compiles no dictionaries. That belongs to kaiwa_app, which is the
 * tool that BUILDS a corpus; the game only ever consumes one (#374).
 *
 * Own process, own config: the installer places a game-specific
 * basic_settings.yml beside this executable (only the dictionaries the
 * games need), so the OCR app and the game never share state — which is
 * also the shape a mobile port wants.
 */

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include <Windows.h>

#include "kaiwa_app.hpp"
#include <resources.h>
#include "dicts/game_corpus.hpp"
#include "update/update_checker.hpp"
#include "kaiwa_runtime.hpp"
#include "kaiwa_snippet.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"
#include <dicts/dict_mgmt.hpp>
#include <nihongo/kotoba_battle.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#define INCBIN_PREFIX font_
#include "../kaiwa_core/cpp/incbin.h"

INCBIN(FontNotoSans, "fonts/NotoSansJP-Regular.ttf");

/* ── The app globals the shared windows expect ──────────────────────────
 * kaiwa_app defines these across main.cc/window.cc; here the shell owns
 * them. The battle window drives overlayWindow directly (decorations,
 * placement, opacity) and reports "the user left" by storing Idle — which
 * for a single-purpose process means exit.
 */
std::atomic<KaiwaMode> kaiwaCurrentMode{KaiwaMode::KotobaBattle};
std::atomic<KaiwaMode> kaiwaLookupReturnMode{KaiwaMode::Idle};
std::atomic<bool> isAppRunning{true};
GLFWwindow *overlayWindow = nullptr;
HWND mainHhiddenWindow = nullptr;

/** The corpus-state cache lives in first_run_window.cc, which this app
 *  does not compile — the shell probes DictManagement directly on its own
 *  timer instead. update_window.cc still notifies here after an update;
 *  nothing to invalidate, so a notification is a no-op.
 */
void invalidateCorpusStateCache()
{
}

/** Centre a window on the monitor under the cursor (window.cc's helper,
 *  reimplemented — window.cc itself is OCR-overlay machinery this app
 *  deliberately does not compile).
 */
void centerWindowOnCursorMonitor(GLFWwindow *window, int winW, int winH)
{
    POINT pt{};
    GetCursorPos(&pt);

    GLFWmonitor *target = glfwGetPrimaryMonitor();
    int count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i)
    {
        int mx = 0;
        int my = 0;
        glfwGetMonitorPos(monitors[i], &mx, &my);
        const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
        if (mode != nullptr && pt.x >= mx && pt.x < mx + mode->width && pt.y >= my && pt.y < my + mode->height)
        {
            target = monitors[i];
            break;
        }
    }
    if (target == nullptr)
    {
        return;
    }

    int mx = 0;
    int my = 0;
    glfwGetMonitorPos(target, &mx, &my);
    const GLFWvidmode *mode = glfwGetVideoMode(target);
    if (mode == nullptr)
    {
        return;
    }
    glfwSetWindowSize(window, winW, winH);
    glfwSetWindowPos(window, mx + (mode->width - winW) / 2, my + (mode->height - winH) / 2);
}

namespace
{

void glfwErrorCallback(int error, const char *description)
{
    LOG_DEBUG("Glfw Error {}: {}\n", error, description);
}

TraceType logTypeFromName(const std::string &name)
{
    if (name == "console")
    {
        return TraceType::console;
    }
    if (name == "devnull" || name == "none")
    {
        return TraceType::devnull;
    }
    return TraceType::file;
}

TraceSeverity logSeverityFromName(const std::string &name)
{
    if (name == "verbose")
    {
        return TraceSeverity::verbose;
    }
    if (name == "debug")
    {
        return TraceSeverity::debug;
    }
    if (name == "warning")
    {
        return TraceSeverity::warning;
    }
    if (name == "error")
    {
        return TraceSeverity::error;
    }
    if (name == "critical")
    {
        return TraceSeverity::critical;
    }
    return TraceSeverity::info;
}

/* ── Update check (#370) ──────────────────────────────────────────────
 *
 * The game is installed by an Inno setup from kaiwalens.org, so it can
 * tell you when a newer one is published. It does NOT install anything
 * itself: it opens the download in a browser and lets Windows and the
 * installer do what they already do well. Checking is one small GET on a
 * worker thread at startup, and a failure is silent — an unreachable
 * update server is not the player's problem.
 */
std::atomic<bool> updateAvailable{false};
std::atomic<bool> updateDismissed{false};
std::mutex updateMutex;
std::string updateVersion;
std::string updateUrl;
std::thread updateThread;

void startUpdateCheck()
{
    updateThread = std::thread(
        []
        {
            const std::string manifest = Settings::SettingsManager::get().getString(
                "update.manifest_url", "https://kaiwalens.org/downloads/kotoba_latest.json");
            const auto info = Update::checkForUpdate(KAIWA_VERSION, manifest);
            if (!info.error.empty())
            {
                LOG_INFO("Update check skipped: {}\n", info.error);
                return;
            }
            if (info.updateAvailable && !info.url.empty())
            {
                {
                    const std::lock_guard<std::mutex> lock(updateMutex);
                    updateVersion = info.version;
                    updateUrl = info.url;
                }
                updateAvailable.store(true);
                LOG_INFO("Update available: {} at {}\n", info.version, info.url);
            }
        });
}

void openInBrowser(const std::string &url)
{
    ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

/// Ask once, on the main thread. A native prompt rather than an ImGui one
/// because the game window owns its frame loop, and an update notice has
/// no business threading itself through the renderer.
void maybePromptForUpdate(HWND owner)
{
    if (!updateAvailable.load() || updateDismissed.exchange(true))
    {
        return;
    }
    std::string version;
    std::string url;
    {
        const std::lock_guard<std::mutex> lock(updateMutex);
        version = updateVersion;
        url = updateUrl;
    }
    const std::string text = "Kotoba Battle " + version + " is available (you have " + KAIWA_VERSION +
                             ").\n\nOpen the download in your browser?\n\n"
                             "Your progress and dictionaries are kept.";
    if (MessageBoxA(owner, text.c_str(), "Update available", MB_YESNO | MB_ICONINFORMATION) == IDYES)
    {
        openInBrowser(url);
    }
}

/* ── The published corpus (#360/#370) ─────────────────────────────────
 *
 * The game does not need to compile dictionaries: a desktop already did
 * that, and `corpus_upload.cmd` published the result. Downloading it is
 * ~62 MB and a few seconds, against several hundred megabytes and a long
 * import — and it is the same artifact, from the same manifest, that the
 * Android app fetches, so both shells provision identically.
 */
namespace
{
std::atomic<bool> corpusFetching{false};
std::atomic<int> corpusPercent{-1};
std::atomic<bool> corpusCancel{false};
std::mutex corpusMutex;
std::string corpusStage;
std::string corpusError;
std::thread corpusThread;

std::string corpusManifestUrl()
{
    // Overridable so a mirror, or a local file:// copy, needs no rebuild.
    return Settings::SettingsManager::get().getString("corpus.manifest_url",
                                                      "https://kaiwalens.org/corpus/corpus_manifest.json");
}

void startCorpusFetch()
{
    if (corpusFetching.exchange(true))
    {
        return;
    }
    corpusCancel.store(false);
    corpusPercent.store(-1);
    {
        const std::lock_guard<std::mutex> lock(corpusMutex);
        corpusStage = "starting";
        corpusError.clear();
    }
    if (corpusThread.joinable())
    {
        corpusThread.join();
    }
    corpusThread = std::thread(
        []
        {
            const auto result = DictManagement::fetchGameCorpus(
                corpusManifestUrl(), Settings::getMainDatabasePath(),
                [](const std::string &stage, int percent)
                {
                    corpusPercent.store(percent);
                    const std::lock_guard<std::mutex> lock(corpusMutex);
                    corpusStage = stage;
                },
                [] { return corpusCancel.load(); });
            {
                const std::lock_guard<std::mutex> lock(corpusMutex);
                corpusStage = result.ok ? "ready" : "failed";
                corpusError = result.error;
            }
            if (result.ok)
            {
                // The corpus changed under the app; anything cached about
                // its emptiness is now wrong.
                invalidateCorpusStateCache();
            }
            corpusFetching.store(false);
        });
}
} // namespace

/** What the games cannot run without.
 *
 *  Asking `isJmDictEmpty()` was the bug behind an evening of confusion: it
 *  answers "is there a dictionary" when the question is "is the corpus
 *  usable". JMdict used to land first in a dictionary run, so the setup
 *  screen disappeared mid-download and the game started on a corpus with
 *  no KANJIDIC and no KanjiVG. That run no longer exists - the game
 *  downloads one prepared corpus - but the check is still the right one:
 *  a half-written or truncated file must not read as ready.
 *
 *  Tatoeba is deliberately NOT here: without it only Sentence Builder and
 *  Pattern Hunt are unavailable, and blocking every mode on the largest
 *  part of the corpus would be worse than saying so on screen.
 */
std::vector<std::string> missingRequiredDictionaries()
{
    std::vector<std::string> missing;
    if (DictManagement::isJmDictEmpty())
    {
        missing.emplace_back("JMdict (words and meanings)");
    }
    if (DictManagement::isKanjiEmpty())
    {
        missing.emplace_back("KANJIDIC (kanji readings and meanings)");
    }
    if (DictManagement::isKanjiVGEmpty())
    {
        missing.emplace_back("KanjiVG (stroke order, kanji components)");
    }
    return missing;
}

/// True when a frame can be rendered at all (minimised windows report a
/// zero framebuffer, and ImGui asserts on a zero display size).
bool framebufferUsable()
{
    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(overlayWindow, &w, &h);
    return w > 0 && h > 0;
}

/* ── Startup banner (#360 field feedback) ─────────────────────────────
 *
 * Between the window appearing and the first real frame sit the font
 * atlas build (the full Japanese ranges — seconds on a cold machine) and
 * the corpus probes. Nothing painted in that gap meant a default white
 * window: the first thing a player ever saw of the game was a glitch.
 * The splash owns that gap — board-navy ground, the tile-chain motif,
 * and an honest status line.
 */
void drawSplashFrame(const char *status)
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    const ImVec4 navy(0.149f, 0.180f, 0.259f, 1.0f);   // #262E42 board
    const ImVec4 paper(0.969f, 0.953f, 0.918f, 1.0f);  // #F7F3EA tile face
    const ImVec4 ink(0.102f, 0.125f, 0.188f, 1.0f);    // #1A2030
    const ImVec4 gold(0.690f, 0.541f, 0.180f, 1.0f);   // #B08A2E

    glClearColor(navy.x, navy.y, navy.z, 1.0f);
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, navy);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
                                        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("KotobaBattleSplash", nullptr, kFlags))
    {
        ImDrawList *draw = ImGui::GetWindowDrawList();
        ImFont *font = ImGui::GetFont();
        const float cx = io.DisplaySize.x * 0.5f;
        const float cy = io.DisplaySize.y * 0.42f;

        // The chain motif: three tiles making 大学 and 学生 — the game in
        // one picture, drawn with primitives so it costs nothing.
        const char *tiles[] = {"\xE5\xA4\xA7", "\xE5\xAD\xA6", "\xE7\x94\x9F"}; // 大 学 生
        constexpr float kTile = 84.0f;
        constexpr float kGap = 34.0f;
        const float rowW = 3.0f * kTile + 2.0f * kGap;
        float x = cx - rowW * 0.5f;
        const float tileY = cy - kTile * 0.5f;
        for (int i = 0; i < 3; ++i)
        {
            const ImVec2 a(x, tileY);
            const ImVec2 b(x + kTile, tileY + kTile);
            draw->AddRectFilled(ImVec2(a.x, a.y + 3.0f), ImVec2(b.x, b.y + 3.0f),
                                ImGui::GetColorU32(ImVec4(0, 0, 0, 0.35f)), 8.0f);
            draw->AddRectFilled(a, b, ImGui::GetColorU32(paper), 8.0f);
            const float glyph = kTile * 0.72f;
            const ImVec2 sz = font->CalcTextSizeA(glyph, FLT_MAX, 0.0f, tiles[i]);
            draw->AddText(font, glyph, ImVec2(a.x + (kTile - sz.x) * 0.5f, a.y + (kTile - sz.y) * 0.5f),
                          ImGui::GetColorU32(ink), tiles[i]);
            if (i < 2)
            {
                const float ax = b.x + kGap * 0.5f;
                const float ay = a.y + kTile * 0.5f;
                draw->AddTriangleFilled(ImVec2(ax - 7.0f, ay - 8.0f), ImVec2(ax + 7.0f, ay),
                                        ImVec2(ax - 7.0f, ay + 8.0f), ImGui::GetColorU32(gold));
            }
            x += kTile + kGap;
        }

        // Name, in both scripts the game lives in.
        const char *title = "\xE3\x81\x93\xE3\x81\xA8\xE3\x81\xB0\xE3\x83\x90\xE3\x83\x88\xE3\x83\xAB"; // ことばバトル
        const float titleSize = 40.0f;
        const ImVec2 titleSz = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, title);
        draw->AddText(font, titleSize, ImVec2(cx - titleSz.x * 0.5f, tileY + kTile + 34.0f),
                      ImGui::GetColorU32(paper), title);
        const char *latin = "K O T O B A   B A T T L E";
        const float latinSize = 15.0f;
        const ImVec2 latinSz = font->CalcTextSizeA(latinSize, FLT_MAX, 0.0f, latin);
        draw->AddText(font, latinSize, ImVec2(cx - latinSz.x * 0.5f, tileY + kTile + 34.0f + titleSize + 10.0f),
                      ImGui::GetColorU32(ImVec4(0.55f, 0.60f, 0.72f, 1.0f)), latin);

        // The honest status, with a walking dot so a slow disk still
        // reads as "working", never as "hung".
        const int dots = static_cast<int>(ImGui::GetTime() * 2.5) % 4;
        std::string line = status;
        for (int i = 0; i < dots; ++i)
        {
            line += '.';
        }
        const float statusSize = 16.0f;
        const ImVec2 statusSz = font->CalcTextSizeA(statusSize, FLT_MAX, 0.0f, status);
        draw->AddText(font, statusSize,
                      ImVec2(cx - statusSz.x * 0.5f, io.DisplaySize.y * 0.80f),
                      ImGui::GetColorU32(ImVec4(0.55f, 0.60f, 0.72f, 1.0f)), line.c_str());

        const std::string version = std::string("v") + KAIWA_VERSION;
        const ImVec2 verSz = font->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, version.c_str());
        draw->AddText(font, 13.0f,
                      ImVec2(io.DisplaySize.x - verSz.x - 14.0f, io.DisplaySize.y - verSz.y - 10.0f),
                      ImGui::GetColorU32(ImVec4(0.42f, 0.47f, 0.58f, 1.0f)), version.c_str());
    }
    ImGui::End();
    ImGui::PopStyleColor();

    ImGui::Render();
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

/** First-run screen: no corpus yet, offer the dictionary download. The
 *  update flow is the shared update_window.cc, writing into THIS app's own
 *  db/ directory per its own basic_settings.yml.
 */
void drawSetupFrame()
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    glClearColor(0.12f, 0.12f, 0.14f, 1.0f);
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.12f, 0.12f, 0.14f, 1.0f));
    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("KotobaBattleSetup", nullptr, kFlags))
    {
        ImGui::TextUnformatted("ことばバトル");
        ImGui::SetWindowFontScale(0.5f);
        ImGui::Spacing();
        ImGui::TextWrapped("The game needs its dictionary. It downloads once - about 62 MB - into this "
                           "app's own folder, and then everything works offline.");
        ImGui::Spacing();
        for (const auto &name : missingRequiredDictionaries())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.55f, 1.0f), "missing: %s", name.c_str());
        }
        if (DictManagement::isTatoebaDictEmpty())
        {
            ImGui::TextDisabled("missing: Tatoeba - only Sentence Builder and Pattern Hunt need it");
        }
        ImGui::Spacing();
        ImGui::TextDisabled("Dictionary data: JMdict/KANJIDIC (c) EDRDG, CC BY-SA 4.0; KanjiVG (c) Ulrich "
                            "Apel, CC BY-SA 3.0; Tatoeba, CC BY 2.0 FR. See LICENSE and "
                            "THIRD-PARTY-NOTICES.md.");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // The game compiles no dictionaries. It downloads the prepared
        // corpus a desktop already built and published, and that is the
        // only path there is (#374).
        //
        // The old "Download dictionaries" button fetched four sources and
        // imported them here: hundreds of megabytes, minutes of work, and
        // every failure mode that came with it - a cancel that did not
        // cancel, a half-finished import that looked complete, a corpus
        // holding JMdict and nothing else. All of it to produce, slowly
        // and unreliably, a worse copy of a file that is 62 MB and
        // already verified.
        const bool fetching = corpusFetching.load();

        ImGui::BeginDisabled(fetching);
        if (ImGui::Button("Download (~62 MB)", ImVec2(240.0f, 40.0f)))
        {
            startCorpusFetch();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!fetching);
        if (ImGui::Button("Cancel", ImVec2(120.0f, 40.0f)))
        {
            corpusCancel.store(true);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(fetching);
        if (ImGui::Button("Quit", ImVec2(120.0f, 40.0f)))
        {
            isAppRunning.store(false, std::memory_order_relaxed);
        }
        ImGui::EndDisabled();

        ImGui::Spacing();
        {
            const std::lock_guard<std::mutex> lock(corpusMutex);
            const int percent = corpusPercent.load();
            if (fetching && percent >= 0)
            {
                ImGui::ProgressBar(static_cast<float>(percent) / 100.0f, ImVec2(360.0f, 0.0f));
            }
            if (!corpusError.empty())
            {
                ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.55f, 1.0f), "%s", corpusError.c_str());
                ImGui::TextDisabled("Check your connection and press Download again.");
            }
            else if (!corpusStage.empty())
            {
                ImGui::TextDisabled("%s", corpusStage.c_str());
            }
        }

        ImGui::SetWindowFontScale(1.0f);
    }
    ImGui::End();
    ImGui::PopStyleColor();

    ImGui::Render();
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace

int main()
{
    kaiwaCoreInit(); // explicit — loading the DLL no longer configures anything (#366)
    {
        const auto &settings = Settings::SettingsManager::get();
        Log::get().configure(logTypeFromName(settings.getString("log_type", "file")));
        Log::get().set_level(logSeverityFromName(settings.getString("log_level", "info")));
    }
    LOG_INFO("=== Kotoba Battle (standalone, #360) ===\n");

    glfwSetErrorCallback(glfwErrorCallback);
    if (!glfwInit())
    {
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    // Born hidden: the window is centred and dressed FIRST, shown once.
    // Splash, setup and game then all live in one place — appearing at
    // the OS default position and jumping to centre a moment later read
    // as two different windows (field feedback).
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    overlayWindow = glfwCreateWindow(860, 720, "ことばバトル — Kotoba Battle", nullptr, nullptr);
    if (overlayWindow == nullptr)
    {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(overlayWindow);
    centerWindowOnCursorMonitor(overlayWindow, 860, 720);
    kotobaBattleWindowAlreadyPlaced();

    // The title-bar icon, by ORDINAL and in both sizes. resources.h
    // defines AppIcon as 101, so the .rc stored the icon under that
    // number — the old LoadIconA(..., "AppIcon") looked up a NAME that
    // never existed and failed silently, which is why the title bar has
    // shown the stock window glyph since day one (field feedback). Class
    // icons cover alt-tab and the taskbar.
    {
        HINSTANCE inst = GetModuleHandleA(nullptr);
        HWND hwnd = glfwGetWin32Window(overlayWindow);
        if (HICON big = static_cast<HICON>(
                LoadImageA(inst, MAKEINTRESOURCEA(AppIcon), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR)))
        {
            SendMessage(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
            SetClassLongPtrA(hwnd, GCLP_HICON, reinterpret_cast<LONG_PTR>(big));
        }
        if (HICON small = static_cast<HICON>(
                LoadImageA(inst, MAKEINTRESOURCEA(AppIcon), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR)))
        {
            SendMessage(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));
            SetClassLongPtrA(hwnd, GCLP_HICONSM, reinterpret_cast<LONG_PTR>(small));
        }
    }
    if (!gladLoadGL())
    {
        LOG_DEBUG("Failed to initialize OpenGL loader!\n");
        return 1;
    }

    // First light: paint the board colour and swap BEFORE any heavy work.
    // Without this the OS shows a default white client area for as long
    // as the font atlas and corpus probes take — the ugly startup window
    // of the field report.
    glfwShowWindow(overlayWindow);
    glClearColor(0.149f, 0.180f, 0.259f, 1.0f); // #262E42
    glClear(GL_COLOR_BUFFER_BIT);
    glfwSwapBuffers(overlayWindow);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(overlayWindow, true);
    ImGui_ImplOpenGL3_Init("#version 330");
    glfwSwapInterval(1);

    // Same font rig as kaiwa_app: embedded Noto Sans JP with the full
    // Japanese ranges, big base size scaled down per-widget by the UI.
    {
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = nullptr; // single fullscreen host window; nothing worth persisting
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

    // The splash owns the remaining pre-game stalls: its first frame pays
    // the font-atlas build (full Japanese ranges) over a navy window
    // instead of a white one, and the corpus probe runs behind it on a
    // worker — the probes open SQLite and can stall on a cold disk.
    drawSplashFrame("Waking up");
    glfwSwapBuffers(overlayWindow);

    startUpdateCheck();
    std::atomic<int> probeResult{-1};
    std::thread probe([&probeResult]
                      { probeResult.store(missingRequiredDictionaries().empty() ? 0 : 1); });
    // The probe thread captures locals by reference, so it must land
    // before this scope is left — but leaving the loop on close and then
    // join()ing cold would freeze the UI thread on exactly the stall the
    // worker exists to hide (review finding). So: a close request only
    // drops the minimum hold; the loop keeps pumping and drawing until
    // the probe lands, and a probe still stuck five seconds after the
    // user asked to leave is taken from it — ExitProcess ends every
    // thread at once, so the by-ref capture never dangles.
    const double splashShownAt = glfwGetTime();
    double closeAskedAt = -1.0;
    while (probeResult.load() < 0 ||
           (closeAskedAt < 0.0 && glfwGetTime() - splashShownAt < 0.7))
    {
        glfwPollEvents();
        if (closeAskedAt < 0.0 && glfwWindowShouldClose(overlayWindow))
        {
            closeAskedAt = glfwGetTime();
        }
        if (closeAskedAt >= 0.0 && glfwGetTime() - closeAskedAt > 5.0)
        {
            LOG_INFO("Corpus probe still running 5s after close; leaving anyway\n");
            ExitProcess(0);
        }
        if (framebufferUsable())
        {
            drawSplashFrame(closeAskedAt >= 0.0 ? "Closing" : "Opening the dictionary");
            glfwSwapBuffers(overlayWindow);
        }
        else
        {
            glfwWaitEventsTimeout(0.05);
        }
    }
    probe.join();
    if (closeAskedAt >= 0.0)
    {
        isAppRunning.store(false, std::memory_order_relaxed);
    }

    // An incomplete corpus means the games refuse politely at best and
    // report nonsense at worst. Raise the download screen and re-probe
    // while it runs. The engine and the lookup pipeline are constructed
    // lazily AFTER setup, so they open the corpus that exists by then.
    bool setupNeeded = probeResult.load() != 0;
    double lastProbe = glfwGetTime();
    double closeRequestedAt = -1.0; // set when the user closes mid-download

    while (isAppRunning.load(std::memory_order_relaxed))
    {
        glfwPollEvents();

        if (setupNeeded && glfwWindowShouldClose(overlayWindow))
        {
            // During setup the battle window's own close handling is not
            // running, so honour the X here - but never abandon a download
            // in flight. Closing mid-run is what left the corpus holding
            // JMdict and nothing else; cancel properly and leave when the
            // worker has actually stopped.
            glfwSetWindowShouldClose(overlayWindow, GLFW_FALSE);
            if (!corpusFetching.load())
            {
                break;
            }
            // Cancel and let the worker unwind - but never wait forever for
            // it. Waiting unconditionally turned an unresponsive Cancel into
            // a window that would not close at all, which is the worse bug
            // of the two.
            if (closeRequestedAt < 0.0)
            {
                closeRequestedAt = glfwGetTime();
                corpusCancel.store(true);
            }
            else if (glfwGetTime() - closeRequestedAt > 10.0)
            {
                LOG_INFO("Update did not stop within 10s of cancelling; leaving anyway\n");
                break;
            }
        }

        if (!framebufferUsable())
        {
            glfwWaitEventsTimeout(0.1);
            continue;
        }

        if (setupNeeded)
        {
            const double now = glfwGetTime();
            if (now - lastProbe > 2.0)
            {
                // Never leave setup while a run is in progress: JMdict
                // merges first, so a mid-run probe sees "enough" long
                // before KANJIDIC and KanjiVG have been fetched.
                // Never probe while the corpus is being installed: these
                // checks OPEN the corpus with SQLite, and the download's
                // last step replaces that very file. Polling it twice a
                // second is what made a verified download fail at the
                // final rename with the file busy (#374).
                setupNeeded = corpusFetching.load() ? true : !missingRequiredDictionaries().empty();
                lastProbe = now;
            }
            drawSetupFrame();
        }
        else
        {
            drawKaiwa_kotobaBattleWindow();
            if (kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::KotobaBattle)
            {
                // The battle window "left" the mode — in the OCR app that
                // returns to the tray; here it is quitting the game.
                isAppRunning.store(false, std::memory_order_relaxed);
            }
        }

        // Once the check has come back, and never during setup — a
        // dialog over a running download is the wrong moment to ask.
        if (!setupNeeded)
        {
            maybePromptForUpdate(glfwGetWin32Window(overlayWindow));
        }

        glfwSwapBuffers(overlayWindow);
    }

    LOG_DEBUG("Kotoba Battle shutting down...\n");

    // Guarantee the process actually dies (#360 review): teardown can be
    // held up by work the shell cannot join — the battle window's detached
    // round-start thread, an engine init still in flight — and a game that
    // lingers in Task Manager after its window closed is a bug regardless
    // of whose thread is to blame. The watchdog gives graceful teardown
    // five seconds, then the OS reclaims everything; SQLite recovers from
    // a hard stop via its journal by design, and the game store commits
    // per round.
    std::thread(
        []
        {
            std::this_thread::sleep_for(std::chrono::seconds(5));
            ExitProcess(0);
        })
        .detach();

    // Only stop what was actually built: get() CONSTRUCTS the lookup
    // pipeline — corpus open, worker start — and a menu-only session never
    // made one. Building it here just to stop it was seconds of exit lag.
    if (SnippetProcessor::exists())
    {
        SnippetProcessor::get().stop();
    }
    Kotoba::KotobaBattle::get().shutdown();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(overlayWindow);
    glfwTerminate();
    // _Exit skips atexit, so settle the library's debts (the metrics
    // report) here; the call is idempotent.
    kaiwaCoreShutdown();
    // Skip static destruction entirely: detached threads (Anki context,
    // round starts) must not be able to hold the corpse in memory.
    std::_Exit(0);
}
