/**
 * @file app_update_window.cc
 * @brief ImGui overlay for application update prompts.
 *
 * The flow (#370): check on a worker, offer,
 * download the INSTALLER ourselves with a progress bar, verify it against
 * the manifest's SHA256, then hand off to a silent Inno install and
 * exit. The installer waits for this process's named mutex to vanish
 * (kaiwa.iss InitializeSetup) and relaunches us with /RELAUNCH=1.
 *
 * This replaces kaiwa_updater.exe, which unpacked a ZIP over the install
 * directory: that bypassed Inno entirely, so the registered version, the
 * uninstaller's file list and anything a newer installer would migrate
 * all drifted from reality.
 *
 * Provides:
 *   - drawKaiwa_appUpdatePrompt()  — modal: version info, release notes,
 *                                    progress bar, install consent
 *   - startBackgroundUpdateCheck() — runs the update check on a worker
 *   - triggerManualUpdateCheck()   — re-runs the check on demand
 *   - launchUpdaterAndExit()       — hands off to the verified installer
 *   - shutdownAppUpdater()         — stops and joins every worker (exit)
 *   - appUpdateUiActive()          — the render loop asks before hiding the
 *                                    overlay in Idle
 *   - showDictionariesPrompt()     — dictionaries this version cannot use
 *                                    (spec 038), or newer ones, in a window
 *                                    of its own with the download
 *   - noteDictionariesInstalled()  — the notice after they went in
 *
 * Every worker here is JOINED, never detached. A joinable std::thread that
 * is destroyed - at static teardown, on exit - calls std::terminate(), and
 * the download worker used to sit joinable from the end of its download
 * until the next one started, which for "Not now" followed by closing the
 * app was never. A detached worker is not better: it outlives glfwTerminate
 * and then calls glfwPostEmptyEvent() on a library that no longer exists.
 */

#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "ui_text.hh"
#include "update/update_checker.hh"
#include "update/model_updater.hh"
#include "update/asr_model.hh"
#include "watch_hearing.hh"
#include "settings/manager.hh"
#include "logger/log.hpp"
#include "imgui.h"
#include "imgui_internal.h" // a window's unclamped size, for fitting the Idle window
// This window opens and closes its own ImGui frame, so it needs the two
// backends and a GL header for the clear, exactly as the other windows do.
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"

#include <cstdint>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <chrono>

#include <GLFW/glfw3.h>

#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/install.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/process.hh"
#include "metrics/profiler.hh"
#include "window_show.hh"
#include "update_policy.hh"
#include "ui_tasks.hh"

// ═══════════════════════════════════════════════════════════════════════════
// Shared state between background thread and UI
// ═══════════════════════════════════════════════════════════════════════════

static std::mutex g_updateMtx;
static Update::UpdateInfo g_updateInfo;
static std::atomic<bool> g_updateCheckDone{false};
static std::atomic<bool> g_updateCheckInProgress{false};
static std::atomic<bool> g_showUpdatePrompt{false};
#ifdef KAIWA_UI_TESTS
/// -1: ask the system; 0 or 1: what the UI test wants (AdminRequired).
static std::atomic<int32_t> g_adminRequiredForTests{-1};
#endif

/// An all-users install that this account cannot approve an update for
/// (spec 027 T028, research R7): the installer would ask for an
/// administrator it cannot get, so the prompt says who can install it and
/// offers no download.
static bool adminRequired()
{
    RECORD_CALL();
#ifdef KAIWA_UI_TESTS
    if (const int32_t forced = g_adminRequiredForTests.load(); forced >= 0)
    {
        return forced == 1;
    }
#endif
    static const bool required = Kaiwa::Platform::Install::mode() == Kaiwa::Platform::Install::Mode::AllUsers &&
                                 !Kaiwa::Platform::Install::canApprove();
    return required;
}
static std::atomic<bool> g_showUpToDate{false};
static std::chrono::steady_clock::time_point g_upToDateTime;
/// A MANUAL check that could not reach the server. The startup check stays
/// silent on failure by design (FR-001) - nobody asked it to run, and an
/// error box on every launch behind a captive portal is noise. A check the
/// user pressed a button for is the opposite case: saying nothing is
/// indistinguishable from a dead button.
static std::atomic<bool> g_showCheckFailed{false};
static std::chrono::steady_clock::time_point g_checkFailedTime;
/// The dictionaries prompt (spec 038): the installed corpus is one this
/// version cannot use, or newer dictionaries are published. Settings says
/// so too, but nobody opens Settings to find out, and a tray balloon fades
/// (owner, 2026-10-04: "who will visit it? it should be a popup").
static std::atomic<bool> g_showDictionariesPrompt{false};
/// The prompt started the download: if the download fails, or the restart
/// that installs it cannot start, the prompt comes back to say so, though
/// it was closed while the download ran.
static std::atomic<bool> g_dictionariesFetchFromPrompt{false};
/// The dictionaries a download staged went in at this start: said once,
/// briefly, as the up-to-date notice is. Timed from its first frame, not
/// from the start, which takes seconds of its own.
static std::atomic<bool> g_showDictionariesInstalled{false};
static std::chrono::steady_clock::time_point g_dictionariesInstalledTime;
static bool g_dictionariesInstalledTimed = false;

/// The speech model prompt (spec 066): Hear found no model on its first use.
/// It asks, downloads on the yes with a bar and a Cancel, and starts Hear
/// when the model is whole; the same shape as the dictionaries prompt.
static std::atomic<bool> g_showAsrPrompt{false};
enum class AsrFlow
{
    Asking,
    Downloading,
    Failed
};
static std::atomic<AsrFlow> g_asrFlow{AsrFlow::Asking};
static std::atomic<int32_t> g_asrPercent{-1};
static std::atomic<bool> g_asrCancel{false};
static std::atomic<bool> g_asrCancelling{false};
static std::atomic<bool> g_asrArrived{false}; ///< the model is whole: Hear starts
static std::atomic<bool> g_asrCorrupt{false};
static std::atomic<bool> g_asrNoSpace{false};
static std::atomic<int64_t> g_asrMegabytes{0};
static std::thread g_asrThread;

/// Where the download lives and how far along it is. The same shape the
/// game uses: nothing installs until the file is complete AND verified,
/// and the player says yes to that specific fact.
enum class UpdateFlow
{
    Idle,
    Downloading,
    Ready,
    Failed
};
static std::atomic<UpdateFlow> g_flow{UpdateFlow::Idle};
static std::atomic<int32_t> g_percent{-1};
static std::string g_installerPath; ///< guarded by g_updateMtx
/// Why the flow failed: a phrase key, and the detail it may carry - a
/// download's own error or a Windows error code, shown as it came
/// (spec 024, research R17 F11). Both guarded by g_updateMtx.
static std::string g_flowErrorKey;
static std::string g_flowErrorDetail;

namespace ui = KaiwaUI::Text;
static std::thread g_downloadThread;
static std::thread g_checkThread;
/// Read by the download worker between chunks; set by shutdown.
static std::atomic<bool> g_cancelDownload{false};
/// Install was pressed and the installer is being started on the Local
/// lane: the button waits for that rather than starting a second one.
static std::atomic<bool> g_launchingInstaller{false};
/// Once set, no worker is started and none touches GLFW again.
static std::atomic<bool> g_shuttingDown{false};
/// Bumped whenever a check brings a manifest whose version or checksum
/// differs from the one before it. A download that started under an older
/// generation is not offered when it completes: readiness is bound to the
/// exact artifact the server advertised, never to "an installer exists"
/// (spec 017 FR-010). Resetting the flow when the manifest changes covers
/// A-ready -> B-advertised; this covers A-downloading -> B-advertised,
/// where the worker cannot be told to forget what it captured.
static std::atomic<uint32_t> g_manifestGeneration{0};
/// The overlay was raised for the update UI and not yet returned to idle.
/// Raising it once, rather than every frame the prompt is drawn, is what
/// stops the overlay stealing focus from whatever the user is doing thirty
/// times a second while a notification sits on screen.
static bool g_overlayRaised = false;
/// This frame's update windows as one size, and the size KaiwaLens's
/// window was last fitted to in Idle (0 when it was not).
static ImVec2 g_idleContent{0.0f, 0.0f};
static ImVec2 g_idleHost{0.0f, 0.0f};

/// The platform's cache folder (spec 027 T007):
/// %LOCALAPPDATA%\KaiwaLens\updates, ~/.cache/KaiwaLens/updates, or
/// updates/ in a build tree. A verified installer survives a declined ask,
/// so the next launch skips the download.
static std::filesystem::path updateStagingDir()
{
    RECORD_CALL();
    return Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::Cache);
}

/// Why the staging folder cannot take a download of @p needed more bytes,
/// as a phrase key, or nullptr when it can (spec 017 T017). A folder that
/// cannot be written to used to surface as curl's "Failed writing received
/// data to disk/application", which names neither the folder nor the fix.
static const char *stagingProblem(const std::filesystem::path &dir, std::uint64_t needed)
{
    RECORD_CALL();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    // The only proof that a folder can be written to is writing to it:
    // permissions, a read-only share and a folder-access guard all look the
    // same from outside.
    const auto probe = dir / ".write-test";
    bool writable = false;
    {
        std::ofstream f(probe, std::ios::binary | std::ios::trunc);
        writable = static_cast<bool>(f << 'x');
    }
    std::filesystem::remove(probe, ec);
    if (!writable)
    {
        return ui::key("update.app.error.staging_unwritable");
    }
    if (needed > 0)
    {
        const auto space = std::filesystem::space(dir, ec);
        if (!ec && space.available < needed)
        {
            return ui::key("update.app.error.staging_full");
        }
    }
    return nullptr;
}

/// Bytes still to fetch for a download of @p total into @p dest, counting
/// what an earlier attempt left in its .part (it is resumed, T014).
static std::uint64_t bytesStillNeeded(const std::string &dest, std::uint64_t total)
{
    RECORD_CALL();
    std::error_code ec;
    const auto have = std::filesystem::file_size(dest + ".part", ec);
    const std::uint64_t got = ec ? 0 : static_cast<std::uint64_t>(have);
    return total > got ? total - got : 0;
}

// ═══════════════════════════════════════════════════════════════════════════
// Background update check
// ═══════════════════════════════════════════════════════════════════════════

/// Body of the check worker. The caller has already claimed
/// g_updateCheckInProgress (see startCheckThread), so two triggers in quick
/// succession cannot both start a worker and then race to join one that is
/// still running.
static void runUpdateCheck(bool manual)
{
    RECORD_CALL();
    g_updateCheckDone.store(false);

    auto &sm = Settings::SettingsManager::get();
    // The channel the release script actually publishes. The old default
    // (/update/latest.json) was never written by any release: this app's
    // auto-update pointed at a URL nothing maintained.
    std::string updateUrl = sm.getString("update.url", "https://kaiwalens.org/downloads/kaiwa_latest.json");
    std::string currentVersion = KAIWA_VERSION;

    // An exception is this check's failure, said as any failed check is;
    // the flags below are reset either way, so a later check can start.
    Update::UpdateInfo info;
    try
    {
        info = Update::checkForUpdate(currentVersion, updateUrl, &g_shuttingDown);
    }
    catch (const std::exception &e)
    {
        info = Update::UpdateInfo{};
        info.error = e.what();
        LOG_ERROR("Update check failed: {}\n", info.error);
    }

    if (info.error.empty())
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        // The staged installer, if any, belongs to the PREVIOUS manifest.
        // Readiness is a claim about one exact file the server advertised;
        // a different version or a different checksum retires it, and the
        // next Download re-fetches (a same-version file on disk is reused
        // by the worker's own hash check, so an unchanged manifest costs
        // nothing).
        const bool changed = g_updateInfo.version != info.version || g_updateInfo.sha256 != info.sha256;
        g_updateInfo = info;
        if (changed)
        {
            g_manifestGeneration.fetch_add(1);
            if (g_flow.load() == UpdateFlow::Ready)
            {
                LOG_INFO("Update manifest changed to {}; the staged installer {} is no longer offered\n", info.version,
                         g_installerPath);
                g_installerPath.clear();
                g_flow.store(UpdateFlow::Idle);
                g_percent.store(-1);
            }
        }
    }
    else
    {
        // A failed check says nothing about the last good manifest, so it
        // does not replace it: a prompt already on screen keeps its version
        // and its staged file rather than going blank.
        LOG_DEBUG("Update check error: {}\n", info.error);
    }

    g_updateCheckDone.store(true);
    g_updateCheckInProgress.store(false);

    // What to show is one tested rule (Update::checkOutcome, spec 017 T022).
    switch (Update::checkOutcome(manual, !info.error.empty(), info.updateAvailable))
    {
    case Update::CheckOutcome::Prompt:
        LOG_DEBUG("Update available: {}\n", info.version);
        g_showUpdatePrompt.store(true);
        break;
    case Update::CheckOutcome::UpToDate:
        LOG_DEBUG("Manual update check: already up to date\n");
        // Manual check, up to date — show transient message
        g_showUpToDate.store(true);
        g_upToDateTime = std::chrono::steady_clock::now();
        break;
    case Update::CheckOutcome::CheckFailed:
        // The reason goes to the log, not to the screen: the reader cannot
        // act on a curl code, and the action is the same whatever it was.
        LOG_INFO("Manual update check failed: {}\n", info.error);
        g_showCheckFailed.store(true);
        g_checkFailedTime = std::chrono::steady_clock::now();
        break;
    case Update::CheckOutcome::Silent:
        break;
    }

    // Wake the GLFW render loop so the UI is refreshed immediately. Not
    // during shutdown: the loop has already exited and GLFW may be gone.
    if (!g_shuttingDown.load())
    {
        glfwPostEmptyEvent();
    }
}

/// Start one check worker, or nothing if one is already running. The flag
/// is claimed HERE, on the caller's thread, so the joinable-but-finished
/// test below is never applied to a worker that is still working.
static void startCheckThread(bool manual)
{
    RECORD_CALL();
    if (g_shuttingDown.load() || g_updateCheckInProgress.exchange(true))
    {
        return;
    }
    if (g_checkThread.joinable())
    {
        g_checkThread.join(); // the previous check; finished, or the flag would have been set
    }
    g_checkThread = std::thread([manual] { runUpdateCheck(manual); });
}

/// Set when the last update did not finish; the tray says so once.
static std::atomic<bool> g_failedInstallNote{false};

/// What the installer's log says about the last update (spec 017 T016).
///
/// A silent install that failed used to leave the user on the old version
/// with nothing said: "install and restart" had been pressed, and the app
/// that came back was the same one. The log it wrote is judged at the next
/// start, once. A failure keeps a copy where Settings' "Open the logs
/// folder" leads, and the tray names it.
static void judgeLastInstall()
{
    RECORD_CALL();
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path log = updateStagingDir() / "install.log";
    if (!fs::is_regular_file(log, ec))
    {
        return;
    }
    const auto written = fs::last_write_time(log, ec);
    const bool recent = !ec && fs::file_time_type::clock::now() - written < std::chrono::minutes(2);
    std::string text;
    {
        std::ifstream in(log, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const Update::InstallLogVerdict verdict = Update::judgeInstallLog(text, recent);
    if (verdict == Update::InstallLogVerdict::StillWriting)
    {
        LOG_INFO("Update: {} is still being written; it is judged at a later start\n", log.string());
        return;
    }

    // Judged once: the log moves aside, so the next start says nothing. A
    // log that cannot move is still held by its installer; the next start
    // judges it then.
    const fs::path judged = updateStagingDir() / "install.last.log";
    fs::remove(judged, ec);
    fs::rename(log, judged, ec);
    if (ec)
    {
        LOG_INFO("Update: {} is still in use ({}); it is judged at a later start\n", log.string(), ec.message());
        return;
    }
    if (verdict == Update::InstallLogVerdict::Succeeded)
    {
        LOG_INFO("Update: the last install finished ({})\n", judged.string());
        return;
    }

    const fs::path kept = Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::State) / "install-failed.log";
    fs::create_directories(kept.parent_path(), ec);
    fs::copy_file(judged, kept, fs::copy_options::overwrite_existing, ec);
    LOG_WARN("Update: the last install did not finish; the installer's log is {}\n",
             ec ? judged.string() : kept.string());
    g_failedInstallNote.store(true);
}

bool takeFailedInstallNote()
{
    return g_failedInstallNote.exchange(false);
}

bool appUpdatesOffered()
{
    return KaiwaUI::appUpdatesOfferedOn(Kaiwa::Platform::session().system, Kaiwa::Platform::session().packaged);
}

void startBackgroundUpdateCheck()
{
    RECORD_CALL();
    if (!appUpdatesOffered())
    {
        // Not a check that failed: there is nothing here to check for. Until
        // 2026-09-30 only macOS was excluded, and a Linux copy read the
        // Windows manifest and would have downloaded and started the Windows
        // installer (sweep 2026-09-30, F02).
        if (Kaiwa::Platform::session().packaged)
        {
            LOG_INFO("Update: not checked; this Windows package is updated by its package manager\n");
            return;
        }
        LOG_INFO("Update: not checked; {}\n", Kaiwa::Platform::session().system == Kaiwa::Platform::System::MacOS
                                                  ? "the macOS developer build is offered no updates"
                                                  : "a Linux copy is updated by installing its new package");
        return;
    }
    // Both read and move files, so the Local lane does them (2026-10-06);
    // nothing waits for them: the tray asks for the failed-install note on
    // a later frame (takeFailedInstallNote), and finds it when it is set.
    KaiwaUI::Tasks::run(
        []
        {
            // Whatever the settings say about checking: an install that
            // failed is news either way.
            judgeLastInstall();
            // Before the enabled check: turning update checks off is not a
            // reason to keep the installers a previous update left behind.
            Update::pruneInstallerStaging(updateStagingDir().string(), "KaiwaLensInstaller-", KAIWA_VERSION);
            // Worked out once and kept; asked here, so the prompt does not
            // ask the system the first time it is drawn.
            (void)adminRequired();
        });

    auto &sm = Settings::SettingsManager::get();
    bool enabled = sm.getBool("update.enabled", true);
    bool checkOnStartup = sm.getBool("update.check_on_startup", true);

    if (!enabled || !checkOnStartup)
    {
        LOG_DEBUG("Update check disabled in settings\n");
        return;
    }

    startCheckThread(false);
}

void triggerManualUpdateCheck()
{
    RECORD_CALL();
    if (!appUpdatesOffered())
    {
        return; // the tray's entry is greyed out there; nothing else asks
    }
    startCheckThread(true);
}

#ifdef KAIWA_UI_TESTS
void appUpdateSetStateForTests(AppUpdateTestState state, const char *version)
{
    RECORD_CALL();
    // Drives the same flags the check worker sets, so the UI under test is
    // the production UI and not a stand-in. Deliberately does not touch the
    // network: the point is to reach states that in production need a real
    // manifest to say something specific.
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        g_updateInfo = Update::UpdateInfo{};
        g_updateInfo.version = version != nullptr ? version : "0.0.0";
        g_updateInfo.url = "https://example.invalid/not-downloaded.exe";
    }
    g_flow.store(state == AppUpdateTestState::UpdateDownloading ? UpdateFlow::Downloading
                 : state == AppUpdateTestState::UpdateReady     ? UpdateFlow::Ready
                                                                : UpdateFlow::Idle);
    g_percent.store(state == AppUpdateTestState::UpdateDownloading ? 40 : -1);
    g_showUpdatePrompt.store(state == AppUpdateTestState::UpdateAvailable ||
                             state == AppUpdateTestState::UpdateDownloading ||
                             state == AppUpdateTestState::UpdateReady || state == AppUpdateTestState::AdminRequired);
    g_adminRequiredForTests.store(state == AppUpdateTestState::AdminRequired ? 1 : -1);
    g_showUpToDate.store(state == AppUpdateTestState::UpToDate);
    g_showCheckFailed.store(state == AppUpdateTestState::CheckFailed);
    g_upToDateTime = std::chrono::steady_clock::now();
    g_checkFailedTime = std::chrono::steady_clock::now();
}
#endif

bool appUpdateUiActive()
{
    return g_showUpdatePrompt.load() || g_showUpToDate.load() || g_showCheckFailed.load() ||
           g_showDictionariesPrompt.load() || g_showDictionariesInstalled.load() || g_showAsrPrompt.load();
}

void showSpeechModelPrompt()
{
    RECORD_CALL();
    if (g_asrFlow.load() != AsrFlow::Downloading)
    {
        // The size is read once, here, not every frame.
        const auto pins = Update::AsrModel::readPinsFile(KaiwaUI::WatchHearing::modelPins());
        g_asrMegabytes.store(pins ? (pins->totalBytes() + 500000) / 1000000 : 0);
        g_asrFlow.store(pins ? AsrFlow::Asking : AsrFlow::Failed);
        g_asrCorrupt.store(false);
    }
    g_showAsrPrompt.store(true);
}

void showDictionariesPrompt()
{
    RECORD_CALL();
    // A flag only: the render loop raises the window. Any thread may ask,
    // the interface tests' coroutine included, where a GLFW call would
    // deadlock the host.
    g_showDictionariesPrompt.store(true);
}

void noteDictionariesInstalled()
{
    RECORD_CALL();
    g_showDictionariesInstalled.store(true);
}

#ifdef KAIWA_UI_TESTS
void showSpeechModelPromptForTests(int64_t megabytes)
{
    RECORD_CALL();
    g_asrMegabytes.store(megabytes);
    g_asrFlow.store(AsrFlow::Asking);
    g_asrCorrupt.store(false);
    g_showAsrPrompt.store(true);
}

void hideSpeechModelPromptForTests()
{
    RECORD_CALL();
    g_showAsrPrompt.store(false);
    g_asrFlow.store(AsrFlow::Asking);
}

void hideDictionariesPromptForTests()
{
    RECORD_CALL();
    g_showDictionariesPrompt.store(false);
    g_dictionariesFetchFromPrompt.store(false);
    g_showDictionariesInstalled.store(false);
    g_dictionariesInstalledTimed = false;
}
#endif

void shutdownAppUpdater()
{
    RECORD_CALL();
    g_shuttingDown.store(true);
    g_cancelDownload.store(true);
    g_asrCancel.store(true);
    if (g_asrThread.joinable())
    {
        g_asrThread.join();
    }
    // The download and the check each stop within one progress callback
    // of their flag: the check's limit is patient now (slow lines), so it
    // is cancelled rather than waited out.
    // Both are joined before GLFW is torn down, so neither can wake a
    // render loop that no longer exists.
    if (g_downloadThread.joinable())
    {
        g_downloadThread.join();
    }
    if (g_checkThread.joinable())
    {
        g_checkThread.join();
    }
}

// ═══════════════════════════════════════════════════════════════════════════
// Launch updater and exit
// ═══════════════════════════════════════════════════════════════════════════

#ifdef KAIWA_UI_TESTS
static std::atomic<bool> g_testUpdateOperation{false};
static std::atomic<bool> g_testInstallerSuccess{true};
static std::atomic<int32_t> g_testInstallerLaunches{0};
static uint32_t g_testDownloadGeneration = 0;

void appUpdateOperationForTests(bool enabled, bool installerSucceeds)
{
    RECORD_CALL();
    g_testUpdateOperation.store(enabled);
    g_testInstallerSuccess.store(installerSucceeds);
    g_testInstallerLaunches.store(0);
}

int32_t appUpdateInstallerLaunchesForTests()
{
    return g_testInstallerLaunches.load();
}
#endif

/// Publish the verified result and continue the operation the user accepted.
static void finishInstallerDownload(const std::string &dest, const std::string &errorKey, const std::string &error,
                                    uint32_t generation)
{
    RECORD_CALL();
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        if (g_shuttingDown.load() || g_cancelDownload.load() || g_manifestGeneration.load() != generation)
        {
            g_flow.store(UpdateFlow::Idle);
            return;
        }
        g_installerPath = error.empty() ? dest : std::string();
        g_flowErrorKey = errorKey;
        g_flowErrorDetail = error;
        g_flow.store(error.empty() ? UpdateFlow::Ready : UpdateFlow::Failed);
        if (!error.empty())
        {
            g_showUpdatePrompt.store(true);
        }
    }
    if (error.empty() && !g_launchingInstaller.exchange(true))
    {
        KaiwaUI::Tasks::run(
            [generation]
            {
                if (!g_shuttingDown.load() && !g_cancelDownload.load() && g_manifestGeneration.load() == generation &&
                    g_flow.load() == UpdateFlow::Ready && !adminRequired())
                {
                    g_showUpdatePrompt.store(true);
                    if (launchUpdaterAndExit())
                    {
                        g_showUpdatePrompt.store(false);
                    }
                }
                g_launchingInstaller.store(false);
            });
    }
    glfwPostEmptyEvent();
}

#ifdef KAIWA_UI_TESTS
void appUpdateCompleteDownloadForTests(bool success, bool stale)
{
    RECORD_CALL();
    finishInstallerDownload("verified-test-installer.exe", ui::key("update.app.error.download"),
                            success ? "" : ui::tr("common.error"), g_testDownloadGeneration - (stale ? 1 : 0));
}
#endif

/// Fetch the installer named by the manifest, verified, on a worker.
static void startInstallerDownload()
{
    RECORD_CALL();
    if (g_shuttingDown.load() || adminRequired())
    {
        return;
    }
#ifdef KAIWA_UI_TESTS
    if (g_testUpdateOperation.load())
    {
        g_testDownloadGeneration = g_manifestGeneration.load();
        g_cancelDownload.store(false);
        g_flow.store(UpdateFlow::Downloading);
        return;
    }
#endif
    Update::UpdateInfo info;
    uint32_t generation;
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        info = g_updateInfo;
        generation = g_manifestGeneration.load();
    }
    if (info.url.empty() || info.sha256.empty())
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        g_flowErrorKey = ui::key("update.app.error.manifest");
        g_flowErrorDetail.clear();
        g_flow.store(UpdateFlow::Failed);
        return;
    }

    if (g_shuttingDown.load())
    {
        return;
    }
    if (g_downloadThread.joinable())
    {
        // The previous run. The UI only offers Download / Try again when
        // the flow is not Downloading, so this worker has finished and the
        // join returns at once - and the thread is never left joinable
        // for static teardown to terminate on.
        g_downloadThread.join();
    }
    g_flow.store(UpdateFlow::Downloading);
    g_percent.store(-1);
    g_cancelDownload.store(false);
    g_downloadThread = std::thread(
        [info, generation]
        {
            std::string dest;
            std::string error;
            std::string errorKey = ui::key("update.app.error.download");
            // An exception is this download's failure: the prompt says so,
            // with Try again, as for any other.
            try
            {
                const auto dir = updateStagingDir();
                dest = (dir / ("KaiwaLensInstaller-" + info.version + ".exe")).string();
                // A completed earlier download of this exact version is kept
                // and reused when a failed operation is retried.
                std::error_code ec;
                if (!(std::filesystem::exists(dest, ec) && Update::verifyFileSha256(dest, info.sha256)))
                {
                    // The folder is judged before a byte is fetched, and
                    // again after a failure: the disk may have filled while
                    // the download ran (T017).
                    const char *problem = stagingProblem(dir, bytesStillNeeded(dest, info.sizeBytes));
                    if (problem == nullptr)
                    {
                        error = Update::downloadFile(
                            info.url, dest, info.sha256, [](int32_t p) { g_percent.store(p); }, &g_cancelDownload);
                        if (!error.empty() && error != Update::kDownloadCancelled)
                        {
                            problem = stagingProblem(dir, bytesStillNeeded(dest, info.sizeBytes));
                        }
                    }
                    if (problem != nullptr)
                    {
                        LOG_INFO("Update staging folder {}: {} (download said: {})\n", dir.string(), problem, error);
                        errorKey = problem;
                        error = dir.string(); // the folder is what the message names
                    }
                }
            }
            catch (const std::exception &e)
            {
                error = e.what();
                if (error.empty())
                {
                    // Non-empty, or the flow would read this as success.
                    error = ui::tr("common.error");
                }
                LOG_ERROR("Installer download failed: {}\n", error);
            }

            if (error == Update::kDownloadCancelled || g_shuttingDown.load())
            {
                // Stopped by shutdown: nothing to report and nobody to
                // report it to.
                g_flow.store(UpdateFlow::Idle);
                return;
            }
            if (g_manifestGeneration.load() != generation)
            {
                // The server advertised something else while this was in
                // flight. The file is complete and verified against ITS
                // manifest, but that is not the manifest on screen, so it
                // is not offered (spec 017 FR-010). It stays on disk under
                // its own version's name, harmless and reusable.
                LOG_INFO("Installer {} finished after the manifest changed; not offering it\n", info.version);
                g_flow.store(UpdateFlow::Idle);
                glfwPostEmptyEvent();
                return;
            }
            finishInstallerDownload(dest, errorKey, error, generation);
        });
}

/// Hand off to the installer and leave. /VERYSILENT: the user already
/// said yes — the wizard has nothing left to ask. The installer's own
/// InitializeSetup waits for our mutex to die before touching files.
///
/// Returns false when the installer process could not be started, with
/// the flow set to Failed and the reason in g_flowError. The verified file
/// stays where it is: "Try again" re-verifies it in milliseconds and starts
/// the install again, rather than downloading it a second time.
bool launchUpdaterAndExit()
{
    RECORD_CALL();
    std::string setup;
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        setup = g_installerPath;
    }
    if (setup.empty())
    {
        LOG_INFO("Cannot install: no verified installer on disk\n");
        std::lock_guard<std::mutex> lock(g_updateMtx);
        g_flowErrorKey = ui::key("update.app.error.no_installer");
        g_flowErrorDetail.clear();
        g_flow.store(UpdateFlow::Failed);
        return false;
    }

#ifdef KAIWA_UI_TESTS
    if (g_testUpdateOperation.load())
    {
        g_testInstallerLaunches.fetch_add(1);
        if (!g_testInstallerSuccess.load())
        {
            std::lock_guard<std::mutex> lock(g_updateMtx);
            g_flowErrorKey = ui::key("update.app.error.start_installer");
            g_flowErrorDetail = "5";
            g_flow.store(UpdateFlow::Failed);
            return false;
        }
        return true; // Keep the host running; production exits below.
    }
#endif
    const std::string log = (updateStagingDir() / "install.log").string();
    LOG_INFO("Launching installer: {} (log {})\n", setup, log);
    if (!Kaiwa::Platform::Process::launch(
            setup, {"/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/RELAUNCH=1", "/LOG=\"" + log + "\""}))
    {
        const std::string code = Kaiwa::Platform::Process::lastError();
        LOG_INFO("CreateProcess failed for the installer (error {})\n", code);
        std::lock_guard<std::mutex> lock(g_updateMtx);
        g_flowErrorKey = ui::key("update.app.error.start_installer");
        g_flowErrorDetail = code;
        g_flow.store(UpdateFlow::Failed);
        return false;
    }

    isAppRunning.store(false);
    return true;
}

// ═══════════════════════════════════════════════════════════════════════════
// ImGui UI
// ═══════════════════════════════════════════════════════════════════════════

/// Bring the overlay window into view so the update UI is visible.
///
/// Once per appearance. This used to run on every frame the prompt was
/// drawn, and glfwFocusWindow on every frame is a focus grab thirty times a
/// second against whatever the user was typing into. The render loop's own
/// Idle handling used to undo the opacity in the same frame; it now asks
/// appUpdateUiActive() first (main.cc), so a single raise holds.
static void ensureOverlayVisible()
{
    RECORD_CALL();
    if (!overlayWindow || g_overlayRaised)
    {
        return;
    }
    g_overlayRaised = true;

    // In Idle the window is the full-screen overlay: it is shown once it
    // has been fitted to the prompt (fitIdleHost), not before.
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Idle)
    {
        glfwSetWindowOpacity(overlayWindow, 1.0f);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    restoreAndShow(overlayWindow);
    glfwFocusWindow(overlayWindow);
}

/// Return the overlay to idle when the update UI is dismissed.
static void returnOverlayToIdle()
{
    RECORD_CALL();
    g_overlayRaised = false;
    if (!overlayWindow || appUpdateUiActive())
    {
        // Something of ours is still on screen (the prompt closing while
        // the up-to-date toast is up, or the reverse); it will do this.
        return;
    }

    // Only go back to idle if no other mode claimed the window.
    auto mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    if (mode == KaiwaMode::Idle)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
        glfwSetWindowOpacity(overlayWindow, 0.0f);
    }
    // The window was fitted to the prompt; the next mode sizes it as it
    // needs (a capture covers the monitor again), within the usual floor.
    if (g_idleHost.x > 0.0f)
    {
        glfwSetWindowSizeLimits(overlayWindow, 640, 480, GLFW_DONT_CARE, GLFW_DONT_CARE);
        g_idleHost = ImVec2(0.0f, 0.0f);
    }
}

/// Where an update window goes: the window's corner in Idle, where the
/// window is then fitted to it; the middle of whatever screen is up
/// otherwise.
static void placeUpdateWindow(ImGuiCond cond)
{
    RECORD_CALL();
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle)
    {
        // Inside ImGui's safe-area padding, which it keeps between an
        // auto-sized window and the screen's edge; fitIdleHost leaves room.
        ImGui::SetNextWindowPos(ImGui::GetStyle().DisplaySafeAreaPadding, ImGuiCond_Always);
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f), cond,
                            ImVec2(0.5f, 0.5f));
}

/// Inside Begin: count this window into the size the Idle window takes.
///
/// What the window WANTS, not the size it got: ImGui caps an auto-sized
/// window at the viewport, and in Idle the viewport is the window being
/// fitted - measured by its own size, the prompt shrank to its title bar
/// and stayed there (seen: 477x50). Its content as last laid out, plus
/// padding and title bar, is not capped. @p minWidth is the width
/// constraint the window was given; @p fixedWidth says it is also its
/// maximum, so the window is exactly that wide whatever its content.
static void noteUpdateWindow(float minWidth, bool fixedWidth = false)
{
    RECORD_CALL();
    const ImGuiWindow *window = ImGui::GetCurrentWindow();
    if (window->ContentSizeIdeal.x <= 0.0f)
    {
        return; // its first frame: nothing laid out to measure yet
    }
    const float w =
        window->ContentSizeIdeal.x + window->WindowPadding.x * 2.0f + window->DecoOuterSizeX1 + window->DecoOuterSizeX2;
    const float h =
        window->ContentSizeIdeal.y + window->WindowPadding.y * 2.0f + window->DecoOuterSizeY1 + window->DecoOuterSizeY2;
    g_idleContent.x = (std::max)(g_idleContent.x, fixedWidth ? minWidth : (std::max)(w, minWidth));
    g_idleContent.y = (std::max)(g_idleContent.y, h);
}

/// After this frame's update windows: in Idle, fit KaiwaLens's window to
/// them, centred on the monitor under the pointer, and show it once its
/// size has settled. Idle, the window is the full-screen overlay, and the
/// prompt used to paint the screen's whole width and height behind
/// itself (field report, 2026-09-24).
static void fitIdleHost()
{
    RECORD_CALL();
    if (!overlayWindow || kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Idle ||
        g_idleContent.x <= 0.0f)
    {
        return;
    }
    // Plus ImGui's safe-area padding on both sides: without it the prompt
    // was held 6 px shorter than the window and lost its buttons' bottom.
    const ImVec2 pad = ImGui::GetStyle().DisplaySafeAreaPadding;
    const int32_t w = static_cast<int32_t>(std::ceil(g_idleContent.x + pad.x * 2.0f));
    const int32_t h = static_cast<int32_t>(std::ceil(g_idleContent.y + pad.y * 2.0f));
    if (w != static_cast<int32_t>(g_idleHost.x) || h != static_cast<int32_t>(g_idleHost.y))
    {
        LOG_DEBUG("Update prompt: fitting the window to {}x{} (content {:.0f}x{:.0f})\n", w, h, g_idleContent.x,
                  g_idleContent.y);
        // No Windows frame: the prompt has its own title bar and close
        // button. The screens that open in this window turn the frame on
        // and leave it, and a second title bar sat above the prompt's.
        if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_TRUE)
        {
            glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
        }
        glfwSetWindowSizeLimits(overlayWindow, 1, 1, GLFW_DONT_CARE, GLFW_DONT_CARE);
        centerWindowOnCursorMonitor(overlayWindow, w, h);
        g_idleHost = ImVec2(static_cast<float>(w), static_cast<float>(h));
        return; // shown next frame, drawn at the size it now has
    }
    glfwSetWindowOpacity(overlayWindow, 1.0f);
}

/// The speech model's download, on a thread of its own: the bar reads its
/// percent, and a finished one is picked up by the next frame.
static void startSpeechModelDownload()
{
    RECORD_CALL();
    if (g_asrThread.joinable())
    {
        g_asrThread.join(); // an earlier one, already finished
    }
    g_asrCancel.store(false);
    g_asrCancelling.store(false);
    g_asrCorrupt.store(false);
    g_asrNoSpace.store(false);
    g_asrPercent.store(-1);
    g_asrFlow.store(AsrFlow::Downloading);
    const std::string pins = KaiwaUI::WatchHearing::modelPins();
    const std::string root = KaiwaUI::WatchHearing::modelsRoot();
    g_asrThread = std::thread(
        [pins, root]
        {
            std::string detail;
            const auto result = Update::AsrModel::download(
                pins, root, [](int64_t done, int64_t total)
                { g_asrPercent.store(total > 0 ? static_cast<int32_t>(done * 100 / total) : -1); }, g_asrCancel,
                detail);
            if (result == Update::AsrModel::Result::Done)
            {
                g_asrArrived.store(true);
            }
            else if (result == Update::AsrModel::Result::Cancelled)
            {
                g_asrFlow.store(AsrFlow::Asking);
            }
            else
            {
                LOG_WARN("Speech model: download failed: {}\n", detail);
                g_asrCorrupt.store(result == Update::AsrModel::Result::Corrupt);
                g_asrNoSpace.store(result == Update::AsrModel::Result::NoSpace);
                g_asrFlow.store(AsrFlow::Failed);
            }
        });
}

/// The speech model prompt's window; true when it was closed. Over whatever
/// is up, in the update prompt's width.
static bool drawSpeechModelPrompt()
{
    RECORD_CALL();
    ensureOverlayVisible();
    const bool idle = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle;
    placeUpdateWindow(ImGuiCond_Appearing);
    const ImGuiStyle &style = ImGui::GetStyle();
    const ImVec2 button(130.0f, 30.0f);
    float promptWidth = (std::max)(450.0f, ImGui::GetFontSize() * 20.0f);
    if (!idle)
    {
        promptWidth = (std::min)(promptWidth, ImGui::GetIO().DisplaySize.x * 0.9f);
    }
    const bool stacked = button.x * 2.0f + style.ItemSpacing.x + style.WindowPadding.x * 2.0f > promptWidth;
    ImGui::SetNextWindowSizeConstraints(ImVec2(promptWidth, 0), ImVec2(promptWidth, FLT_MAX));

    bool open = true;
    bool closed = false;
    if (ImGui::Begin(ui::label("update.asr.title", "KaiwaLensSpeechModel"), &open,
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoSavedSettings | (idle ? ImGuiWindowFlags_NoMove : 0)))
    {
        noteUpdateWindow(promptWidth, /*fixedWidth=*/true);
        ImGui::PushTextWrapPos(0.0f);
        const AsrFlow flow = g_asrFlow.load();
        if (flow == AsrFlow::Downloading)
        {
            ImGui::TextUnformatted(ui::tr("update.asr.downloading"));
            const int32_t percent = g_asrPercent.load();
            if (percent >= 0)
            {
                const std::string text = ui::fill("common.percent", {{"value", ui::number(percent)}});
                ImGui::ProgressBar(static_cast<float>(percent) / 100.0f, ImVec2(-FLT_MIN, 0.0f), text.c_str());
            }
            else
            {
                ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-FLT_MIN, 0.0f), "");
            }
            ImGui::Spacing();
            const bool cancelling = g_asrCancelling.load();
            ImGui::BeginDisabled(cancelling);
            if (kaiwaButton(cancelling ? ui::label("setup.cancelling") : ui::label("setup.cancel"), button))
            {
                g_asrCancelling.store(true);
                g_asrCancel.store(true);
            }
            ImGui::EndDisabled();
        }
        else if (flow == AsrFlow::Failed)
        {
            kaiwaStatusText(KaiwaStatus::Danger, std::string_view(g_asrNoSpace.load()   ? ui::tr("update.asr.no_space")
                                                                  : g_asrCorrupt.load() ? ui::tr("update.asr.corrupt")
                                                                                        : ui::tr("update.asr.failed")));
            ImGui::Spacing();
            if (kaiwaPrimaryButton(ui::label("update.prompt.try_again"), button))
            {
                startSpeechModelDownload();
            }
            if (!stacked)
            {
                ImGui::SameLine();
            }
            if (kaiwaButton(ui::label("update.prompt.close"), button))
            {
                closed = true;
            }
        }
        else
        {
            ImGui::TextColored(kaiwaTheme().accentText, "%s",
                               ui::fill("update.asr.headline", {{"size", ui::number(g_asrMegabytes.load())}}).c_str());
            ImGui::Spacing();
            if (kaiwaPrimaryButton(ui::label("update.prompt.download"), button))
            {
                startSpeechModelDownload();
            }
            if (!stacked)
            {
                ImGui::SameLine();
            }
            if (kaiwaButton(ui::label("update.prompt.later"), button))
            {
                closed = true;
            }
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    return closed || !open;
}

/// The download, from the dictionaries prompt; the prompt follows it.
static void startDictionariesDownload()
{
    RECORD_CALL();
    if (startPublishedCorpusFetch())
    {
        g_dictionariesFetchFromPrompt.store(true);
    }
}

/// The dictionaries prompt's window, over whatever is up; true when the
/// learner closed it. What it offers is Settings' own (drawCorpusBlock):
/// the same download, the same restart, the same phrases, so the two
/// cannot disagree.
static bool drawDictionariesPrompt()
{
    RECORD_CALL();
    ensureOverlayVisible();

    const PublishedCorpusView fetch = getPublishedCorpusView();
    const bool finished = fetch.hasResult && !fetch.running;
    if (finished)
    {
        // What happened is on screen: closing it now is no reason for it to
        // come back.
        g_dictionariesFetchFromPrompt.store(false);
    }

    // Too old for this version, or newer ones out: one window, two headlines.
    const CorpusOfferView offer = getCorpusOfferView();
    const char *headline =
        offer.required.empty() ? ui::tr("update.dictionaries.newer") : ui::tr("update.dictionaries.required");

    const bool idle = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle;
    placeUpdateWindow(ImGuiCond_Appearing);
    // The update prompt's width: as wide as the headline, at least 450 px and
    // at most twenty font-heights, past which it wraps; and never narrower
    // than its widest row of buttons, which do not wrap - the shorter
    // headline, "Newer dictionaries are available.", left Not now half
    // outside the window. One width for every step, so it does not jump.
    const ImGuiStyle &style = ImGui::GetStyle();
    const ImVec2 button(130.0f, 30.0f);
    const auto buttonWidth = [&style, &button](const char *key)
    { return (std::max)(button.x, ImGui::CalcTextSize(ui::tr(key)).x + style.FramePadding.x * 2.0f); };
    const float buttons =
        (std::max)(buttonWidth("update.prompt.download") + style.ItemSpacing.x + buttonWidth("update.prompt.later"),
                   buttonWidth("update.prompt.try_again") + style.ItemSpacing.x + buttonWidth("update.prompt.close"));
    const float widest = (std::max)(450.0f, ImGui::GetFontSize() * 20.0f);
    float promptWidth =
        (std::max)(std::clamp(ImGui::CalcTextSize(headline).x + style.WindowPadding.x * 2.0f, 450.0f, widest),
                   buttons + style.WindowPadding.x * 2.0f);
    if (!idle)
    {
        promptWidth = (std::min)(promptWidth, ImGui::GetIO().DisplaySize.x * 0.9f);
    }
    // A row of buttons wider than the window can be - a long translation
    // over a small screen - is stacked rather than cut off.
    const bool stacked = buttons + style.WindowPadding.x * 2.0f > promptWidth;
    ImGui::SetNextWindowSizeConstraints(ImVec2(promptWidth, 0), ImVec2(promptWidth, FLT_MAX));

    bool open = true;
    bool closed = false;
    if (ImGui::Begin(ui::label("update.dictionaries.title", "KaiwaLensDictionaries"), &open,
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoSavedSettings | (idle ? ImGuiWindowFlags_NoMove : 0)))
    {
        noteUpdateWindow(promptWidth, /*fixedWidth=*/true);
        ImGui::PushTextWrapPos(0.0f);
        if (fetch.running)
        {
            // The stage is a token the download reports; its sentence is the
            // one Settings and the setup screen show.
            const std::string stageKey = ui::keyFor("update.corpus.", fetch.stage);
            ImGui::TextUnformatted(!fetch.stage.empty() && ui::has(stageKey) ? ui::tr(stageKey)
                                                                             : ui::tr("setup.stage.default"));
            if (fetch.percent >= 0)
            {
                const std::string percent = ui::fill("common.percent", {{"value", ui::number(fetch.percent)}});
                ImGui::ProgressBar(static_cast<float>(fetch.percent) / 100.0f, ImVec2(-FLT_MIN, 0.0f), percent.c_str());
            }
            else
            {
                // A step with no total: motion, not a bar stuck at 0.
                ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-FLT_MIN, 0.0f), "");
            }
            ImGui::Spacing();
            ImGui::BeginDisabled(fetch.cancelRequested);
            if (kaiwaButton(fetch.cancelRequested ? ui::label("setup.cancelling") : ui::label("setup.cancel"), button))
            {
                requestPublishedCorpusCancel();
            }
            ImGui::EndDisabled();
        }
        else if (finished && fetch.success && fetch.restartNeeded)
        {
            // Installed at once: KaiwaLens restarts to put it in
            // (installDownloadedDictionaries), unless that could not start.
            if (fetch.restartFailed)
            {
                kaiwaStatusText(KaiwaStatus::Danger, ui::tr("setup.status.restart_failed"));
                ImGui::Spacing();
                if (kaiwaButton(ui::label("update.prompt.close"), button))
                {
                    closed = true;
                }
            }
            else
            {
                ImGui::TextUnformatted(ui::tr("update.corpus.installing"));
            }
        }
        else if (finished && !fetch.success && !fetch.cancelRequested)
        {
            // What failed and the one thing to do; the reason is under
            // Details in Settings, and in the log.
            kaiwaStatusText(KaiwaStatus::Danger, ui::tr("settings.dictionaries.failed"));
            ImGui::Spacing();
            if (kaiwaPrimaryButton(ui::label("update.prompt.try_again"), button))
            {
                startDictionariesDownload();
            }
            if (!stacked)
            {
                ImGui::SameLine();
            }
            if (kaiwaButton(ui::label("update.prompt.close"), button))
            {
                closed = true;
            }
        }
        else
        {
            // At rest, or after a cancelled download: what is wrong or new,
            // and the download.
            ImGui::TextColored(kaiwaTheme().accentText, "%s", headline);
            if (offer.downloadBytes > 0)
            {
                kaiwaHint(
                    ui::fill("settings.dictionaries.download_size",
                             {{"size", ui::number(static_cast<int64_t>((offer.downloadBytes + 500000) / 1000000))}}));
            }
            ImGui::Spacing();
            if (kaiwaPrimaryButton(ui::label("update.prompt.download"), button))
            {
                startDictionariesDownload();
            }
            if (!stacked)
            {
                ImGui::SameLine();
            }
            if (kaiwaButton(ui::label("update.prompt.later"), button))
            {
                closed = true;
            }
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    return closed || !open;
}

void drawKaiwa_appUpdatePrompt()
{
    RECORD_CALL();

    // A download the dictionaries prompt started has ended while the prompt
    // was closed. Downloaded, it goes in at once and is said after the
    // restart; a failure, or a restart that could not start, brings the
    // prompt back. A cancelled one says nothing: the learner stopped it.
    if (g_dictionariesFetchFromPrompt.load() && !g_showDictionariesPrompt.load())
    {
        const PublishedCorpusView fetch = getPublishedCorpusView();
        if (!fetch.running && fetch.hasResult && (!fetch.success || fetch.restartFailed))
        {
            g_dictionariesFetchFromPrompt.store(false);
            if (fetch.restartFailed || !fetch.cancelRequested)
            {
                g_showDictionariesPrompt.store(true);
            }
        }
    }

    // The speech model is whole: the prompt goes, and Hear begins, as if its
    // hotkey had found everything in place.
    if (g_asrArrived.exchange(false))
    {
        g_showAsrPrompt.store(false);
        g_asrFlow.store(AsrFlow::Asking);
        returnOverlayToIdle();
        startHearSelection();
    }

    // Nothing to show costs nothing. Checked before a frame is opened
    // because main.cc calls this every iteration, in every mode.
    const bool anythingToShow = g_showUpToDate.load() || g_showCheckFailed.load() || g_showUpdatePrompt.load() ||
                                g_showDictionariesPrompt.load() || g_showDictionariesInstalled.load() ||
                                g_showAsrPrompt.load();
    if (!anythingToShow)
    {
        return;
    }

    // The render loop owns the frame; this only draws into it.
    //
    // It used to call ImGui::Begin without opening one at all, which is an
    // access violation rather than an assertion — the application simply
    // closed. That was invisible for as long as the update check pointed at
    // a URL that 404'd and none of these three messages could be reached.
    //
    // In Idle no mode window has set a clear colour this frame, so this
    // does; in any other mode that window has already chosen one and this
    // must not override it.
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle)
    {
        kaiwaClearToGround();
    }

    g_idleContent = ImVec2(0.0f, 0.0f);

    // "Up to date" transient message (3s)
    if (g_showUpToDate.load())
    {
        ensureOverlayVisible();

        auto elapsed = std::chrono::steady_clock::now() - g_upToDateTime;
        if (elapsed > std::chrono::seconds(3))
        {
            g_showUpToDate.store(false);
            returnOverlayToIdle();
        }
        else
        {
            placeUpdateWindow(ImGuiCond_Always);
            // A width to start from, not a limit: the line decides (spec 024).
            ImGui::SetNextWindowSizeConstraints(ImVec2(350, 0), ImVec2(FLT_MAX, FLT_MAX));
            if (ImGui::Begin("##UpToDate", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            {
                noteUpdateWindow(350.0f);
                kaiwaStatusText(KaiwaStatus::Success, ui::fill("update.app.up_to_date", {{"version", KAIWA_VERSION}}));
            }
            ImGui::End();
        }
    }

    // The same shape for a manual check that could not reach the server.
    // One line: what happened, and the only thing worth doing about it
    // (docs/UI-WRITING.md). No curl code, no URL, no explanation of the
    // retry schedule.
    if (g_showCheckFailed.load())
    {
        ensureOverlayVisible();

        if (std::chrono::steady_clock::now() - g_checkFailedTime > std::chrono::seconds(4))
        {
            g_showCheckFailed.store(false);
            returnOverlayToIdle();
        }
        else
        {
            placeUpdateWindow(ImGuiCond_Always);
            // A width to start from, not a limit: the line decides (spec 024).
            ImGui::SetNextWindowSizeConstraints(ImVec2(350, 0), ImVec2(FLT_MAX, FLT_MAX));
            if (ImGui::Begin("##UpdateCheckFailed", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            {
                noteUpdateWindow(350.0f);
                kaiwaStatusText(KaiwaStatus::Warning, std::string_view(ui::tr("update.app.check_failed")));
                ImGui::TextUnformatted(ui::tr("update.app.check_failed_hint"));
            }
            ImGui::End();
        }
    }

    // The dictionaries that went in at this start (they install at once:
    // KaiwaLens restarted for them). Said briefly, as up to date is.
    if (g_showDictionariesInstalled.load())
    {
        ensureOverlayVisible();
        if (!g_dictionariesInstalledTimed)
        {
            g_dictionariesInstalledTimed = true;
            g_dictionariesInstalledTime = std::chrono::steady_clock::now();
        }
        if (std::chrono::steady_clock::now() - g_dictionariesInstalledTime > std::chrono::seconds(3))
        {
            g_showDictionariesInstalled.store(false);
            returnOverlayToIdle();
        }
        else
        {
            placeUpdateWindow(ImGuiCond_Always);
            // A width to start from, not a limit: the line decides (spec 024).
            ImGui::SetNextWindowSizeConstraints(ImVec2(350, 0), ImVec2(FLT_MAX, FLT_MAX));
            if (ImGui::Begin("##DictionariesInstalled", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            {
                noteUpdateWindow(350.0f);
                kaiwaStatusText(KaiwaStatus::Success, std::string_view(ui::tr("update.dictionaries.installed")));
            }
            ImGui::End();
        }
    }

    // Update prompt. The dictionaries prompt waits behind it: one prompt at
    // a time, and a newer KaiwaLens may want newer dictionaries still. It
    // waits, too, while the learner is in the middle of something - a
    // capture, a card, the reading strip - and shows in Idle or Settings.
    if (!g_showUpdatePrompt.load())
    {
        const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
        if (g_showAsrPrompt.load() && (mode == KaiwaMode::Idle || mode == KaiwaMode::Settings))
        {
            if (drawSpeechModelPrompt())
            {
                // Closed: not fitted again to a prompt that is gone, which
                // would leave the window its size; it goes back to Idle.
                g_showAsrPrompt.store(false);
                returnOverlayToIdle();
                return;
            }
            // In Idle the window is the full-screen overlay: it is fitted to
            // the prompt and shown once it has settled, as the others are.
            fitIdleHost();
            return;
        }
        if (g_showDictionariesPrompt.load() && (mode == KaiwaMode::Idle || mode == KaiwaMode::Settings) &&
            drawDictionariesPrompt())
        {
            // Closed: not fitted again to a prompt that is gone, which would
            // leave the window its size; it goes back to Idle.
            g_showDictionariesPrompt.store(false);
            returnOverlayToIdle();
            return;
        }
        fitIdleHost();
        return;
    }

    ensureOverlayVisible();

    Update::UpdateInfo info;
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        info = g_updateInfo;
    }

    const bool idle = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle;
    placeUpdateWindow(ImGuiCond_Appearing);
    // One width, chosen here: at least 450 px, and as wide as the headline
    // (a fixed 450 cut it off, and a translation is longer; spec 024,
    // FR-009). Everything else wraps to it. Growing the window to its
    // content instead let the status line - which does not wrap in a
    // window that sizes itself - set the width, and the buttons' centring
    // pushed that line right as the window grew (field report, 0.40.34).
    // ...but not past twenty font-heights (the English headline is about
    // nineteen): a longer one (a
    // translation, the pseudo-language) wraps instead of widening the
    // prompt across the screen.
    const float widest = (std::max)(450.0f, ImGui::GetFontSize() * 20.0f);
    float promptWidth =
        std::clamp(ImGui::CalcTextSize(ui::tr("update.app.available")).x + ImGui::GetStyle().WindowPadding.x * 2.0f,
                   450.0f, widest);
    if (!idle)
    {
        promptWidth = (std::min)(promptWidth, ImGui::GetIO().DisplaySize.x * 0.9f);
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(promptWidth, 0), ImVec2(promptWidth, FLT_MAX));

    bool open = true;
    if (ImGui::Begin(ui::label("update.prompt.title", "KaiwaLensAppUpdate"), &open,
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoSavedSettings | (idle ? ImGuiWindowFlags_NoMove : 0)))
    {
        noteUpdateWindow(promptWidth, /*fixedWidth=*/true);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kaiwaTheme().accentText, "%s", ui::tr("update.app.available"));
        ImGui::PopTextWrapPos();
        ImGui::Spacing();

        // A table, not spaces in a format string: those only lined up in
        // English, in a fixed-width font (spec 024, research R17 F2).
        if (ImGui::BeginTable("##versions", 2, ImGuiTableFlags_SizingFixedFit))
        {
            kaiwaLabelValue(ui::tr("update.app.current_version"), KAIWA_VERSION);
            kaiwaLabelValue(ui::tr("update.app.new_version"), info.version);
            ImGui::EndTable();
        }
        ImGui::Spacing();
        // From here, text wraps at the width chosen above. Not in the table:
        // its columns size to their content, and wrapping there wraps every
        // character onto a line of its own.
        ImGui::PushTextWrapPos(0.0f);

        if (!info.releaseNotes.empty())
        {
            ImGui::Separator();
            ImGui::TextWrapped("%s", ui::tr("update.app.release_notes"));
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, kaiwaTheme().inkSoft);
            ImGui::TextWrapped("%s", info.releaseNotes.c_str());
            ImGui::PopStyleColor();
            ImGui::Spacing();
        }

        ImGui::Separator();
        ImGui::Spacing();

        // Left-aligned with everything above. The row used to be centred by
        // moving the cursor, which moved whatever came next: in two of the
        // three states that was a status line, not the buttons.
        const float buttonWidth = 130.0f;

        // Accepting Update covers download, verification and installation.
        // The window shows progress; failures require an explicit retry.
        const UpdateFlow flow = g_flow.load();
        if (flow == UpdateFlow::Downloading)
        {
            const int32_t percent = g_percent.load();
            const float fraction = percent >= 0 ? static_cast<float>(percent) / 100.0f : 0.0f;
            const std::string overlay = percent >= 0 ? ui::fill("common.percent", {{"value", ui::number(percent)}})
                                                     : std::string(ui::tr("update.app.starting"));
            ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 0.0f), overlay.c_str());
            kaiwaHint(ui::tr("update.app.downloading"));
        }
        else if (flow == UpdateFlow::Ready)
        {
            kaiwaHint(ui::tr("update.app.installing"));
        }
        else if (flow == UpdateFlow::Failed)
        {
            std::string errorKey;
            std::string errorDetail;
            {
                std::lock_guard<std::mutex> lock(g_updateMtx);
                errorKey = g_flowErrorKey;
                errorDetail = g_flowErrorDetail;
            }
            kaiwaStatusText(KaiwaStatus::Danger, std::string_view(ui::tr("update.app.failed")));
            if (!errorKey.empty())
            {
                ImGui::TextWrapped("%s", ui::fill(errorKey, {{"detail", errorDetail}}).c_str());
            }
            ImGui::Spacing();
            if (kaiwaButton(ui::label("update.prompt.try_again"), ImVec2(buttonWidth, 30)))
            {
                startInstallerDownload();
            }
            ImGui::SameLine();
            if (kaiwaButton(ui::label("update.prompt.close"), ImVec2(buttonWidth, 30)))
            {
                g_showUpdatePrompt.store(false);
                returnOverlayToIdle();
            }
        }
        else if (adminRequired())
        {
            // Nothing to download: this account could not install it.
            ImGui::TextWrapped("%s", ui::tr("update.app.admin_needed"));
            ImGui::Spacing();
            if (kaiwaButton(ui::label("update.prompt.later"), ImVec2(buttonWidth, 30)))
            {
                g_showUpdatePrompt.store(false);
                returnOverlayToIdle();
            }
        }
        else
        {
            kaiwaHint(ui::tr("update.app.relaunch"));
            ImGui::PushStyleColor(ImGuiCol_Button, kaiwaTheme().accent);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kaiwaTheme().accentHover);
            ImGui::PushStyleColor(ImGuiCol_Text, kaiwaTheme().accentInk);
            if (kaiwaButton(ui::label("update.prompt.update"), ImVec2(buttonWidth, 30)))
            {
                startInstallerDownload();
            }
            ImGui::PopStyleColor(3);

            ImGui::SameLine();

            if (kaiwaButton(ui::label("update.prompt.later"), ImVec2(buttonWidth, 30)))
            {
                g_showUpdatePrompt.store(false);
                returnOverlayToIdle();
            }
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    fitIdleHost();

    if (!open)
    {
        g_showUpdatePrompt.store(false);
        returnOverlayToIdle();
    }
}
