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

#include <cstdio>
#include <string_view>
#include <variant>

#include "kaiwa/platform/crashdump.hpp"
#include "kaiwa/platform/fatal.hpp"
#include "kaiwa/platform/desktop.hpp"
#include "kaiwa/platform/display.hpp"
#include "kaiwa/platform/icon.hpp"
#include "kaiwa/platform/install.hpp"
#include "kaiwa/platform/instance.hpp"
#include "kaiwa/platform/locations.hpp"
#include "kaiwa/platform/migration.hpp"
#include "kaiwa/platform/platform.hpp"
#include "kaiwa/platform/process.hpp"
#include "kaiwa/platform/prompt.hpp"

#include "kaiwa_app.hpp"
#include <resources.h>
#include "dicts/game_corpus.hpp"
#include "update/update_checker.hpp"
#include "update/model_updater.hpp"
#include "kaiwa_runtime.hpp"
#include "kaiwa_snippet.hpp"
#include "kaiwa_theme.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"
#include <dicts/dict_mgmt.hpp>
#include <nihongo/kotoba_battle.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>
#include <thread>
#include <vector>

#include "app_fonts.hpp"
#include "metrics/profiler.hpp"

/* ── The app globals the shared windows expect ──────────────────────────
 * kaiwa_app defines these across main.cc/window.cc; here the shell owns
 * them. The battle window drives overlayWindow directly (decorations,
 * placement, opacity) and reports "the user left" by storing Idle — which
 * for a single-purpose process means exit.
 */
/// The application's name on a Linux desktop (spec 026 FR-019).
constexpr const char *kDesktopId = "org.kaiwalens.KotobaBattle";

std::atomic<KaiwaMode> kaiwaCurrentMode{KaiwaMode::KotobaBattle};
std::atomic<KaiwaMode> kaiwaLookupReturnMode{KaiwaMode::Idle};
std::atomic<bool> isAppRunning{true};
GLFWwindow *overlayWindow = nullptr;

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
    RECORD_CALL();
    // Where the pointer is not known (a Wayland session), the primary monitor.
    const auto pointer = Kaiwa::Platform::Display::pointer();
    const int px = pointer ? pointer->first : -1000000;
    const int py = pointer ? pointer->second : -1000000;

    GLFWmonitor *target = glfwGetPrimaryMonitor();
    int count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i)
    {
        int mx = 0;
        int my = 0;
        glfwGetMonitorPos(monitors[i], &mx, &my);
        const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
        if (mode != nullptr && px >= mx && px < mx + mode->width && py >= my && py < my + mode->height)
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

/* ── Update flow (#370, field redesign) ───────────────────────────────
 *
 * The game downloads its own installer — with progress in the window
 * title — verifies it against the manifest's SHA256, ASKS, and only
 * then hands off to a silent Inno install and closes itself. The
 * installer waits for this process's named mutex to vanish (see
 * kotoba.iss InitializeSetup — the direct answer to "can ISS wait for
 * a process": yes, on a mutex the OS frees at process death), installs
 * unattended, and relaunches the game via /RELAUNCH=1.
 *
 * Checking stays one small GET on a worker at startup; an unreachable
 * update server is not the player's problem.
 */
std::atomic<bool> updateAvailable{false};
std::atomic<bool> updateDismissed{false};
std::mutex updateMutex;
std::string updateVersion;
std::string updateUrl;
std::string updateSha;
std::string updateInstallerPath; ///< set when downloaded and verified
std::string updateError;
std::thread updateThread;
std::thread updateDownloadThread;
enum class UpdateFlow
{
    Idle,
    Downloading,
    Ready,
    Failed
};
std::atomic<UpdateFlow> updateFlow{UpdateFlow::Idle};
std::atomic<int> updatePercent{-1};

/// Where this install keeps its own downloads: the platform's cache folder
/// (spec 026 T040, spec 027) - %LOCALAPPDATA%\KotobaBattle\updates on
/// Windows, ~/.cache/KotobaBattle/updates for a package, and updates/
/// beside the executable in a build tree.
std::filesystem::path updateStagingDir()
{
    return Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::Cache);
}

/// What the platform has to say, once a frame: a logout's SIGTERM, or a
/// second start asking this one to come forward (spec 026 T039).
void handlePlatformEvents()
{
    Kaiwa::Platform::pump();
    Kaiwa::Platform::Event event;
    while (Kaiwa::Platform::nextEvent(event))
    {
        if (std::holds_alternative<Kaiwa::Platform::QuitRequested>(event))
        {
            // As the window's X: the close handling that follows cancels a
            // download in flight properly rather than abandoning it.
            LOG_INFO("Quit requested by the system\n");
            glfwSetWindowShouldClose(overlayWindow, GLFW_TRUE);
        }
        else if (const auto *command = std::get_if<Kaiwa::Platform::InstanceCommand>(&event))
        {
            LOG_INFO("Instance command '{}' from a second start\n", command->command);
            if (command->command == "activate")
            {
                glfwShowWindow(overlayWindow);
                glfwFocusWindow(overlayWindow);
            }
            else if (command->command == "quit")
            {
                glfwSetWindowShouldClose(overlayWindow, GLFW_TRUE);
            }
        }
    }
}

void startUpdateCheck()
{
    updateThread = std::thread(
        []
        {
            const std::string manifest = Settings::SettingsManager::get().getString(
                "update.manifest_url", "https://kaiwalens.org/downloads/kotoba_latest.json");
            Update::UpdateInfo info;
            try
            {
                info = Update::checkForUpdate(KAIWA_VERSION, manifest);
            }
            catch (const std::exception &e)
            {
                info.error = e.what(); // skipped, as any failed check is
            }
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
                    updateSha = info.sha256;
                }
                updateAvailable.store(true);
                LOG_INFO("Update available: {} at {}\n", info.version, info.url);
            }
        });
}

void startInstallerDownload()
{
    updateFlow.store(UpdateFlow::Downloading);
    updatePercent.store(-1);
    updateDownloadThread = std::thread(
        []
        {
            std::string url;
            std::string sha;
            std::string version;
            {
                const std::lock_guard<std::mutex> lock(updateMutex);
                url = updateUrl;
                sha = updateSha;
                version = updateVersion;
            }
            std::string dest;
            std::string error;
            try
            {
                dest = (updateStagingDir() / ("KotobaBattleInstaller-" + version + ".exe")).string();
                std::error_code ec;
                if (!(std::filesystem::exists(dest, ec) && Update::verifyFileSha256(dest, sha)))
                {
                    error = Update::downloadFile(url, dest, sha, [](int p) { updatePercent.store(p); });
                }
            }
            catch (const std::exception &e)
            {
                // This download's failure, said as any other.
                error = e.what();
                if (error.empty())
                {
                    error = "an unexpected error";
                }
            }
            {
                const std::lock_guard<std::mutex> lock(updateMutex);
                updateInstallerPath = dest;
                updateError = error;
            }
            updateFlow.store(error.empty() ? UpdateFlow::Ready : UpdateFlow::Failed);
        });
}

/// Hand off to the installer and leave. /VERYSILENT: the player already
/// said yes — the wizard has nothing left to ask. The installer's own
/// InitializeSetup waits for our mutex to die before touching files.
void launchInstallerAndExit()
{
    std::string setup;
    {
        const std::lock_guard<std::mutex> lock(updateMutex);
        setup = updateInstallerPath;
    }
    const std::string log = (updateStagingDir() / "install.log").string();
    LOG_INFO("Launching installer: {} (log {})\n", setup, log);
    if (!Kaiwa::Platform::Process::launch(
            setup, {"/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/RELAUNCH=1", "/LOG=\"" + log + "\""}))
    {
        const std::lock_guard<std::mutex> lock(updateMutex);
        updateError = std::format("Could not start the installer (error {}).", Kaiwa::Platform::Process::lastError());
        updateFlow.store(UpdateFlow::Failed);
        return;
    }
    isAppRunning.store(false, std::memory_order_relaxed);
}

/// The move out of the old install folder (spec 027 T021), kept for the
/// one-time message once the window is up.
Kaiwa::Platform::Migration::Result g_moved;

/// Said once, on the main thread, like the update notice below: that the
/// files moved (FR-009), or, while something is left, what stayed.
void maybeTellAboutMove(GLFWwindow *owner)
{
    static bool told = false;
    if (told)
    {
        return;
    }
    told = true;
    using Kaiwa::Platform::Prompt::Kind;
    if (g_moved.announce)
    {
        Kaiwa::Platform::Prompt::tell("Kotoba Battle",
                                      "Kotoba Battle now keeps your games and settings where the system keeps each "
                                      "program's own files, no longer beside the program itself.",
                                      Kind::Information, owner);
    }
    else if (!g_moved.finished)
    {
        std::string text = "Some of your Kotoba Battle files could not move to their new place yet. They are used "
                           "where they are, and will be moved at the next start:\n";
        for (const auto &reason : g_moved.reasons)
        {
            text += "\n" + reason;
        }
        Kaiwa::Platform::Prompt::tell("Kotoba Battle", text, Kind::Warning, owner);
    }
    if (Kaiwa::Platform::Migration::takeOldCopyNotice("KotobaBattle"))
    {
        Kaiwa::Platform::Prompt::tell("Kotoba Battle",
                                      "The previous version of Kotoba Battle is still installed. Your games have "
                                      "moved to this one, so the old one can go: Settings > Apps > Installed apps, "
                                      "the Kotoba Battle entry with the older version number.",
                                      Kind::Information, owner);
    }
}

/// Ask once, on the main thread. A native prompt rather than an ImGui one
/// because the game window owns its frame loop, and an update notice has
/// no business threading itself through the renderer.
void maybePromptForUpdate(GLFWwindow *owner)
{
    if (!updateAvailable.load() || updateDismissed.exchange(true))
    {
        return;
    }
    std::string version;
    {
        const std::lock_guard<std::mutex> lock(updateMutex);
        version = updateVersion;
    }
    // An all-users install this account cannot update (spec 027 T028):
    // say who can, and download nothing.
    if (Kaiwa::Platform::Install::mode() == Kaiwa::Platform::Install::Mode::AllUsers &&
        !Kaiwa::Platform::Install::canApprove())
    {
        Kaiwa::Platform::Prompt::tell("Update available",
                                      "Kotoba Battle " + version + " is available (you have " + KAIWA_VERSION +
                                          ").\n\nIt is installed for everyone on this computer, so an administrator "
                                          "needs to install the new version.",
                                      Kaiwa::Platform::Prompt::Kind::Information, owner);
        return;
    }
    const std::string text = "Kotoba Battle " + version + " is available (you have " + KAIWA_VERSION +
                             ").\n\nDownload it now? You can keep playing while it downloads - "
                             "nothing installs until you say so.";
    if (Kaiwa::Platform::Prompt::askYesNo("Update available", text, Kaiwa::Platform::Prompt::Kind::Information, owner))
    {
        startInstallerDownload();
    }
}

/// Per-frame: the window title is the progress bar (visible from the
/// taskbar, zero extra chrome), and the Ready/Failed asks fire once.
void updateFlowTick(GLFWwindow *owner)
{
    static constexpr const char *kBaseTitle =
        "\xe3\x81\x93\xe3\x81\xa8\xe3\x81\xb0\xe3\x83\x90\xe3\x83\x88\xe3\x83\xab "
        "\xe2\x80\x94 Kotoba Battle";
    static int titledPercent = -2; // -2 = base title in place
    static UpdateFlow announced = UpdateFlow::Idle;
    const UpdateFlow flow = updateFlow.load();

    if (flow == UpdateFlow::Downloading)
    {
        const int percent = updatePercent.load();
        if (percent != titledPercent)
        {
            const std::string title = percent >= 0 ? std::format("{} - downloading update {}%", kBaseTitle, percent)
                                                   : std::format("{} - downloading update...", kBaseTitle);
            glfwSetWindowTitle(overlayWindow, title.c_str());
            titledPercent = percent;
        }
        return;
    }
    if (titledPercent != -2)
    {
        glfwSetWindowTitle(overlayWindow, kBaseTitle);
        titledPercent = -2;
    }
    if (flow == announced)
    {
        return;
    }
    announced = flow;
    if (flow == UpdateFlow::Ready)
    {
        std::string version;
        {
            const std::lock_guard<std::mutex> lock(updateMutex);
            version = updateVersion;
        }
        const std::string text = "Kotoba Battle " + version +
                                 " is downloaded and verified.\n\nInstall now? The game closes, updates "
                                 "silently, and reopens by itself.\n\nYour progress and dictionaries "
                                 "are kept.";
        if (Kaiwa::Platform::Prompt::askYesNo("Ready to update", text, Kaiwa::Platform::Prompt::Kind::Question, owner))
        {
            launchInstallerAndExit();
        }
        // No: the verified installer stays in updates/ — the next launch
        // skips the download and comes straight back to this ask.
    }
    else if (flow == UpdateFlow::Failed)
    {
        std::string error;
        {
            const std::lock_guard<std::mutex> lock(updateMutex);
            error = updateError;
        }
        Kaiwa::Platform::Prompt::tell("Update", "The update could not be completed.\n\n" + error,
                                      Kaiwa::Platform::Prompt::Kind::Warning, owner);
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
    // Overridable so a mirror needs no rebuild. http(s) only: the
    // vendored libcurl is built without the file protocol, and a file://
    // URL here fails with `Protocol "file" not supported`.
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
            // An exception is this download's failure, shown as any other.
            DictManagement::CorpusFetch result;
            try
            {
                result = DictManagement::fetchPublishedCorpus(
                    corpusManifestUrl(), Settings::getMainDatabasePath(),
                    [](const std::string &stage, int percent)
                    {
                        corpusPercent.store(percent);
                        const std::lock_guard<std::mutex> lock(corpusMutex);
                        corpusStage = stage;
                    },
                    [] { return corpusCancel.load(); });
            }
            catch (const std::exception &e)
            {
                result = DictManagement::CorpusFetch{};
                result.ok = false;
                result.error = e.what();
            }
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

    const ImVec4 navy(0.149f, 0.180f, 0.259f, 1.0f); // #262E42 board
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
        // One banner, drawn by the battle window's shared painter - the
        // startup screen and the in-game loading screen must not drift
        // apart, and the game's face belongs to the game.
        drawKotobaBanner(status, 0.42f);
        const std::string version = std::string("v") + KAIWA_VERSION;
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const ImVec2 verSz = ImGui::GetFont()->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, version.c_str());
        draw->AddText(ImGui::GetFont(), 13.0f,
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
    // Draws into the frame the main loop opened, like the battle window.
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
}

} // namespace

static int runKotobaBattle(int argc, char **argv)
{
    RECORD_CALL();
    // What this system offers and which implementation each service uses,
    // on stderr, for bug reports (spec 026, contracts/command-channel.md).
    // "Restart now" after a dictionary update (update_window.cc) starts the
    // new copy first and says so: it waits for the old one to go.
    bool restarted = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--log-session")
        {
            Kaiwa::Platform::printReport({"KotobaBattle", /*overlay=*/false});
            return 0;
        }
        // Undo what an AppImage's first start put in the desktop's menus.
        if (std::string_view(argv[i]) == "--remove-desktop-entry")
        {
            const bool removed = Kaiwa::Platform::Desktop::remove(kDesktopId);
            (void)std::fprintf(stderr, "%s\n", removed ? "Removed." : Kaiwa::Platform::Desktop::lastError().c_str());
            return removed ? 0 : 1;
        }
        restarted = restarted || std::string_view(argv[i]) == "--restarted";
    }

    // One copy (spec 026 T039). The lock is also the installer's handshake:
    // kotoba.iss waits for it to disappear before touching files, and the
    // platform holds it until the process ends. A second start hands over
    // to the running copy where the system has a channel (Linux), and says
    // so where it has none - two copies would write one match history.
    if (!Kaiwa::Platform::Instance::acquire("KotobaBattle", restarted ? 15000 : 0))
    {
        if (Kaiwa::Platform::Instance::send("KotobaBattle", "activate") != "ok")
        {
            Kaiwa::Platform::Prompt::tell("Kotoba Battle", "Kotoba Battle is already running.",
                                          Kaiwa::Platform::Prompt::Kind::Information);
        }
        return 0;
    }

    // The session, before GLFW: on Linux it chooses GLFW's platform.
    if (!Kaiwa::Platform::init({"KotobaBattle", /*overlay=*/false}))
    {
        return 1;
    }
    Kaiwa::Platform::Instance::listen();

    // Where things live (spec 026 T039-T040, spec 027 T006): every
    // installed copy names its folders - the known folders on Windows, the
    // XDG ones on Linux - before anything reads the settings; a build tree
    // keeps everything beside the executable and names nothing.
    Kaiwa::Platform::Locations::init("KotobaBattle");
    // A crash leaves its dump in the CrashDumps folder (spec 027 T016), in
    // either install mode; --test-crash proves it (quickstart §2).
    Kaiwa::Platform::CrashDump::install(Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::CrashDumps),
                                        "KotobaBattle", KAIWA_VERSION);
    for (int i = 1; i < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--test-crash")
        {
            Kaiwa::Platform::CrashDump::crashNow();
        }
    }
    // Proves the last resort (the test book): an error thrown in a background
    // thread, which nothing catches, ends the program told and dumped.
    for (int i = 1; i < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--test-fatal")
        {
            std::thread([] { throw std::runtime_error("--test-fatal: a background task failed on purpose"); }).join();
        }
    }
    // An install from before spec 027 kept the player's files beside the
    // program: they move now, before anything opens them (FR-008).
    g_moved = Kaiwa::Platform::Migration::runAtStart("KotobaBattle");
    const auto folders = Kaiwa::Platform::Locations::coreFolders();
    KaiwaCoreConfig coreConfig;
    coreConfig.configPath = folders.configFile;
    coreConfig.appDir = folders.appDir;
    coreConfig.resourcesDir = folders.resourcesDir;
    coreConfig.modelsDir = folders.modelsDir;
    coreConfig.stateDir = folders.stateDir;
    // Files still in the old install folder are used there (FR-008).
    coreConfig.corpusPath = folders.corpusPath;
    coreConfig.userDataDir = folders.userDataDir;
    kaiwaCoreInit(coreConfig); // explicit — loading the DLL no longer configures anything (#366)

    // An AppImage puts itself in the desktop's menus (FR-019); elsewhere
    // the installer or the package did.
    {
        const auto result = Kaiwa::Platform::Desktop::ensure({kDesktopId,
                                                              "Kotoba Battle",
                                                              "Japanese vocabulary game",
                                                              "Learn Japanese words by playing",
                                                              {"Education", "Game"}});
        using Kaiwa::Platform::Desktop::Result;
        if (result == Result::Written || result == Result::Updated)
        {
            LOG_INFO("Desktop entry {}\n", result == Result::Written ? "written" : "updated for this file");
        }
        else if (result == Result::Failed || !Kaiwa::Platform::Desktop::lastError().empty())
        {
            LOG_INFO("Desktop entry: {}\n", Kaiwa::Platform::Desktop::lastError());
        }
    }
    {
        const auto &settings = Settings::SettingsManager::get();
        Log::get().configure(logTypeFromName(settings.getString("log_type", "file")),
                             Settings::getStatePath("log.txt"));
        Log::get().set_level(logSeverityFromName(settings.getString("log_level", "info")));
    }
    LOG_INFO("=== Kotoba Battle (standalone, #360) ===\n");
    for (const auto &step : g_moved.steps) // FR-015, now that there is a log
    {
        LOG_INFO("{}\n", step);
    }

    // Download debris from a previous run: an unpack that died beside the
    // corpus, installers this version has made redundant. The scratch
    // folder itself is swept by kaiwaCoreInit; these two live elsewhere
    // for reasons of their own (update/scratch.hpp).
    DictManagement::settleCorpusFiles(Settings::getMainDatabasePath());
    Update::pruneInstallerStaging(updateStagingDir().string(), "KotobaBattleInstaller-", KAIWA_VERSION);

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
    // The name the dock matches against the desktop entry's StartupWMClass
    // (X11) or file name (Wayland); ignored on Windows.
    glfwWindowHintString(GLFW_X11_CLASS_NAME, kDesktopId);
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, kDesktopId);
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, kDesktopId);
    overlayWindow = glfwCreateWindow(860, 720, "ことばバトル — Kotoba Battle", nullptr, nullptr);
    if (overlayWindow == nullptr)
    {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(overlayWindow);
    // The board is laid out for 860x720 and smaller has never been tested
    // (UI-LAY-004, NC-2). The floor is the design size rather than a guess
    // at how far it could shrink: it can grow freely, and the untested
    // region is simply unreachable. Lower it when someone has looked at
    // what the grid does there.
    glfwSetWindowSizeLimits(overlayWindow, 860, 720, GLFW_DONT_CARE, GLFW_DONT_CARE);
    centerWindowOnCursorMonitor(overlayWindow, 860, 720);
    kotobaBattleWindowAlreadyPlaced();

    // The title-bar icon, by ORDINAL and in both sizes. resources.h
    // defines AppIcon as 101, so the .rc stored the icon under that
    // number — the old LoadIconA(..., "AppIcon") looked up a NAME that
    // never existed and failed silently, which is why the title bar has
    // shown the stock window glyph since day one (field feedback). Class
    // icons cover alt-tab and the taskbar.
    Kaiwa::Platform::Icon::apply(overlayWindow);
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

    // The PALETTE only, and deliberately not applyKaiwaTheme: the game paints
    // its own board and its own widgets, and having the application style
    // imposed here is exactly the regression this avoids. What it needs from
    // the palette is the status colours used by the shared dictionary-download
    // screen, which have to be the dark set to be legible on this ground.
    kaiwaSetPalette(KaiwaThemeMode::Dark);
    ImGui_ImplGlfw_InitForOpenGL(overlayWindow, true);
    ImGui_ImplOpenGL3_Init("#version 330");
    glfwSwapInterval(1);

    // Same font rig as kaiwa_app: embedded Noto Sans JP with the full
    // Japanese ranges, big base size scaled down per-widget by the UI.
    {
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = nullptr; // single fullscreen host window; nothing worth persisting
        io.Fonts->Clear();
        // No glyph-range list: ImGui 1.92 loads glyphs on demand with this
        // backend, and the list was only ever read by the legacy preload
        // path (spec 024, research R12).
        // The bundled fonts through FreeType, the fallback merged (app_fonts.hpp).
        KaiwaUI::Fonts::addBundled(io.Fonts, 21.0f)->Scale = 2.0f;
    }

    // The splash owns the remaining pre-game stalls: its first frame pays
    // the font-atlas build (full Japanese ranges) over a navy window
    // instead of a white one, and the corpus probe runs behind it on a
    // worker — the probes open SQLite and can stall on a cold disk.
    drawSplashFrame("Waking up");
    glfwSwapBuffers(overlayWindow);

    // Linux packages update themselves with spec 026 US6; until then the
    // Windows installer's manifest must not be offered to them.
    if (Kaiwa::Platform::session().system == Kaiwa::Platform::System::Windows)
    {
        startUpdateCheck();
    }
    else
    {
        LOG_INFO(
            "Update check: not offered on this system until the Linux packages update themselves (spec 026 US6)\n");
    }
    std::atomic<int> probeResult{-1};
    std::thread probe(
        [&probeResult]
        {
            // A corpus that cannot even be asked is not ready: the setup
            // screen, not a splash waiting for an answer that never comes.
            bool ready = false;
            try
            {
                ready = missingRequiredDictionaries().empty();
            }
            catch (const std::exception &e)
            {
                LOG_ERROR("The corpus could not be checked: {}\n", e.what());
            }
            probeResult.store(ready ? 0 : 1);
            if (ready)
            {
                // Warm the snippet pipeline behind the splash: the stroke
                // widget draws through ITS corpus connection, which opens
                // lazily — cold, the first table kanji rendered as a font
                // glyph and only healed into strokes seconds later (field
                // report). Constructing it here means the first match's
                // kanji is stroke-drawn from frame one.
                SnippetProcessor::get();
            }
        });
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
    while (probeResult.load() < 0 || (closeAskedAt < 0.0 && glfwGetTime() - splashShownAt < 0.7))
    {
        handlePlatformEvents();
        glfwPollEvents();
        if (closeAskedAt < 0.0 && glfwWindowShouldClose(overlayWindow))
        {
            closeAskedAt = glfwGetTime();
        }
        if (closeAskedAt >= 0.0 && glfwGetTime() - closeAskedAt > 5.0)
        {
            LOG_INFO("Corpus probe still running 5s after close; leaving anyway\n");
            Kaiwa::Platform::Process::exitNow(0);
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
        handlePlatformEvents();
        glfwPollEvents();

        // One frame per iteration, owned here rather than by whichever
        // screen happens to draw. The battle window and the setup screen
        // are alternatives, and while each opened its own frame the choice
        // between them was also a choice about who managed ImGui state.
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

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
            maybeTellAboutMove(overlayWindow);
            maybePromptForUpdate(overlayWindow);
            updateFlowTick(overlayWindow);
        }

        ImGui::Render();
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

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
            Kaiwa::Platform::Process::exitNow(0);
        })
        .detach();

    // Only stop what was actually built: get() CONSTRUCTS the lookup
    // pipeline — corpus open, worker start — and a menu-only session never
    // made one. Building it here just to stop it was seconds of exit lag.
    if (SnippetProcessor::exists())
    {
        SnippetProcessor::get().stop();
    }
    // Before shutdown(), not after: it frees what they are still using.
    joinKotobaBackgroundWork();
    Kotoba::KotobaBattle::get().shutdown();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(overlayWindow);
    glfwTerminate();
    Kaiwa::Platform::Instance::release();
    Kaiwa::Platform::shutdown();
    // _Exit skips atexit, so settle the library's debts (the metrics
    // report) here; the call is idempotent.
    kaiwaCoreShutdown();
    // Skip static destruction entirely: detached threads (Anki context,
    // round starts) must not be able to hold the corpse in memory.
    std::_Exit(0);
}

int main(int argc, char **argv)
{
    RECORD_CALL();
    // An error nothing else handles - here or in any thread - ends the game
    // told, logged and dumped, never as a bare crash (Kaiwa::Platform::Fatal).
    Kaiwa::Platform::Fatal::install(
        [](const std::string &detail)
        {
            const std::string logs = Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::State).string();
            Kaiwa::Platform::Prompt::tell("Kotoba Battle",
                                          "Kotoba Battle met an error it cannot recover from and has to close:\n\n" +
                                              detail + "\n\nIts log and a crash report are in " + logs +
                                              ". Sending them with a word about what you were doing helps fix it.",
                                          Kaiwa::Platform::Prompt::Kind::Error);
        },
        [] { Kaiwa::Platform::CrashDump::writeNow(); });
    return Kaiwa::Platform::Fatal::guard([&] { return runKotobaBattle(argc, argv); });
}
