/**
 * @file app_update_window.cc
 * @brief ImGui overlay for application update prompts.
 *
 * Provides:
 *   - drawKaiwa_appUpdatePrompt()  — modal with version info, release notes,
 *                                    "Update Now" / "Later" buttons
 *   - startBackgroundUpdateCheck() — spawns a detached thread to call the
 *                                    update checker API
 *   - triggerManualUpdateCheck()   — re-runs the check on demand
 *   - launchUpdaterAndExit()       — spawns kaiwa_updater.exe and exits app
 */

#include "kaiwa_app.hpp"
#include "update/update_checker.hpp"
#include "settings/manager.hpp"
#include "logger/log.hpp"
#include "imgui/imgui.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <chrono>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <processthreadsapi.h>
#endif

// ═══════════════════════════════════════════════════════════════════════════
// Shared state between background thread and UI
// ═══════════════════════════════════════════════════════════════════════════

static std::mutex g_updateMtx;
static Update::UpdateInfo g_updateInfo;
static std::atomic<bool> g_updateCheckDone{false};
static std::atomic<bool> g_updateCheckInProgress{false};
static std::atomic<bool> g_showUpdatePrompt{false};
static std::atomic<bool> g_showUpToDate{false};
static std::chrono::steady_clock::time_point g_upToDateTime;

// ═══════════════════════════════════════════════════════════════════════════
// Background update check
// ═══════════════════════════════════════════════════════════════════════════

static void runUpdateCheck(bool manual)
{
    if (g_updateCheckInProgress.load())
        return;

    g_updateCheckInProgress.store(true);
    g_updateCheckDone.store(false);

    auto &sm = Settings::SettingsManager::get();
    std::string updateUrl = sm.getString("update.url",
                                          "https://kaiwalens.org/update/latest.json");
    std::string currentVersion = KAIWA_VERSION;

    auto info = Update::checkForUpdate(currentVersion, updateUrl);

    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        g_updateInfo = info;
    }

    g_updateCheckDone.store(true);
    g_updateCheckInProgress.store(false);

    if (info.updateAvailable)
    {
        g_showUpdatePrompt.store(true);
    }
    else if (manual && info.error.empty())
    {
        // Manual check, up to date — show transient message
        g_showUpToDate.store(true);
        g_upToDateTime = std::chrono::steady_clock::now();
    }
}

void startBackgroundUpdateCheck()
{
    auto &sm = Settings::SettingsManager::get();
    bool enabled = sm.getBool("update.enabled", true);
    bool checkOnStartup = sm.getBool("update.check_on_startup", true);

    if (!enabled || !checkOnStartup)
    {
        LOG_DEBUG("Update check disabled in settings\n");
        return;
    }

    std::thread([]() { runUpdateCheck(false); }).detach();
}

void triggerManualUpdateCheck()
{
    std::thread([]() { runUpdateCheck(true); }).detach();
}

// ═══════════════════════════════════════════════════════════════════════════
// Launch updater and exit
// ═══════════════════════════════════════════════════════════════════════════

void launchUpdaterAndExit()
{
    Update::UpdateInfo info;
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        info = g_updateInfo;
    }

    if (info.url.empty() || info.sha256.empty())
    {
        LOG_INFO("Cannot launch updater: missing URL or SHA256\n");
        return;
    }

    // Determine paths
    auto &sm = Settings::SettingsManager::get();
    std::string appDir = sm.getAppDir();
    if (appDir.empty())
    {
        // Fallback: directory of current executable
        char buf[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, buf, MAX_PATH);
        std::string exePath(buf);
        auto slash = exePath.find_last_of("\\/");
        appDir = (slash != std::string::npos) ? exePath.substr(0, slash) : ".";
    }

#ifdef _WIN32
    // Build command line for kaiwa_updater.exe
    DWORD pid = GetCurrentProcessId();
    std::string updaterPath = appDir + "\\kaiwa_updater.exe";

    std::string cmdLine = "\"" + updaterPath + "\""
                          " --pid=" + std::to_string(pid) +
                          " --url=" + info.url +
                          " --sha256=" + info.sha256 +
                          " --app-dir=\"" + appDir + "\"";

    LOG_INFO("Launching updater: {}\n", cmdLine);

    STARTUPINFOA si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};

    if (!CreateProcessA(nullptr, const_cast<char *>(cmdLine.c_str()),
                        nullptr, nullptr, FALSE,
                        CREATE_NEW_CONSOLE, nullptr, appDir.c_str(), &si, &pi))
    {
        LOG_INFO("Failed to launch updater (error {})\n", GetLastError());
        return;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    // Signal app to exit
    isAppRunning.store(false);
#endif
}

// ═══════════════════════════════════════════════════════════════════════════
// ImGui UI
// ═══════════════════════════════════════════════════════════════════════════

void drawKaiwa_appUpdatePrompt()
{
    // "Up to date" transient message (3s)
    if (g_showUpToDate.load())
    {
        auto elapsed = std::chrono::steady_clock::now() - g_upToDateTime;
        if (elapsed > std::chrono::seconds(3))
        {
            g_showUpToDate.store(false);
        }
        else
        {
            ImGui::SetNextWindowPos(
                ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
                       ImGui::GetIO().DisplaySize.y * 0.5f),
                ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(350, 0));
            if (ImGui::Begin("##UpToDate", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings))
            {
                ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.0f),
                                   "KaiwaLens is up to date (v%s)", KAIWA_VERSION);
            }
            ImGui::End();
        }
    }

    // Update prompt
    if (!g_showUpdatePrompt.load())
        return;

    Update::UpdateInfo info;
    {
        std::lock_guard<std::mutex> lock(g_updateMtx);
        info = g_updateInfo;
    }

    ImGui::SetNextWindowPos(
        ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f,
               ImGui::GetIO().DisplaySize.y * 0.5f),
        ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(450, 0));

    bool open = true;
    if (ImGui::Begin("Update Available##AppUpdate", &open,
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        ImGui::TextColored(ImVec4(0.2f, 0.8f, 1.0f, 1.0f),
                           "A new version of KaiwaLens is available!");
        ImGui::Spacing();

        ImGui::Text("Current version: %s", KAIWA_VERSION);
        ImGui::Text("New version:     %s", info.version.c_str());
        ImGui::Spacing();

        if (!info.releaseNotes.empty())
        {
            ImGui::Separator();
            ImGui::TextWrapped("Release Notes:");
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.8f, 0.8f, 0.8f, 1.0f));
            ImGui::TextWrapped("%s", info.releaseNotes.c_str());
            ImGui::PopStyleColor();
            ImGui::Spacing();
        }

        ImGui::Separator();
        ImGui::Spacing();

        float buttonWidth = 130.0f;
        float spacing = ImGui::GetStyle().ItemSpacing.x;
        float totalWidth = buttonWidth * 2 + spacing;
        float windowWidth = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX((windowWidth - totalWidth) * 0.5f + ImGui::GetCursorPosX());

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.55f, 0.15f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.2f, 0.7f, 0.2f, 1.0f));
        if (ImGui::Button("Update Now", ImVec2(buttonWidth, 30)))
        {
            g_showUpdatePrompt.store(false);
            launchUpdaterAndExit();
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();

        if (ImGui::Button("Later", ImVec2(buttonWidth, 30)))
        {
            g_showUpdatePrompt.store(false);
        }
    }
    ImGui::End();

    if (!open)
        g_showUpdatePrompt.store(false);
}
