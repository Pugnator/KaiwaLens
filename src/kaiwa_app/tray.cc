#include <windows.h>
#include <shellapi.h>
#include <string>
#include "tray.hpp"
#include "kaiwa_app.hpp"
#include "kaiwa_runtime.hpp"
#include "logger/log.hpp"
#include "ui_text.hpp"
#include "imgui.h"
#include <GLFW/glfw3.h>
#include "metrics/profiler.hpp"

namespace KaiwaTray
{

namespace
{
/// Menu entry ids: what TrayCommand carries back.
enum Item : int
{
    kSettings = 2,
    kExit = 4,
    kAnki = 5,
    kWordGames = 6,
    kCheckUpdates = 7,
    kWriteProfile = 8
};

void raiseOverlay(KaiwaMode mode)
{
    kaiwaCurrentMode.store(mode, std::memory_order_relaxed);
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    glfwRestoreWindow(overlayWindow);
    glfwFocusWindow(overlayWindow);
}
} // namespace

Kaiwa::Platform::TrayMenu buildMenu()
{
    RECORD_CALL();
    // Built each time the menu opens, so it is always in the current
    // language (spec 024) and offers the profile report only while
    // profiling is on.
    Kaiwa::Platform::TrayMenu menu;
    const auto item = [&menu](int id, const char *key)
    {
        Kaiwa::Platform::TrayItem entry;
        entry.id = id;
        entry.label = KaiwaUI::Text::tr(key);
        menu.items.push_back(entry);
    };
    item(kSettings, KaiwaUI::Text::key("tray.settings"));
    item(kAnki, KaiwaUI::Text::key("tray.anki"));
    item(kWordGames, KaiwaUI::Text::key("tray.word_games"));
    item(kCheckUpdates, KaiwaUI::Text::key("tray.check_updates"));
    if (Kaiwa::Metrics::enabled())
    {
        // The timing report without quitting: profiling is on by default,
        // and this is how a session gets read.
        item(kWriteProfile, KaiwaUI::Text::key("tray.write_profile"));
    }
    Kaiwa::Platform::TrayItem separator;
    separator.separator = true;
    menu.items.push_back(separator);
    item(kExit, KaiwaUI::Text::key("tray.exit"));
    return menu;
}

void onCommand(int id)
{
    RECORD_CALL();
    switch (id)
    {
    case kSettings:
        LOG_DEBUG("Settings clicked\n");
        raiseOverlay(KaiwaMode::Settings);
        break;
    case kExit:
        LOG_DEBUG("Exit clicked\n");
        isAppRunning = false;
        break;
    case kAnki:
        LOG_DEBUG("Anki Deck Browser clicked\n");
        raiseOverlay(KaiwaMode::AnkiDeckBrowser);
        break;
    case kWordGames:
    {
        LOG_DEBUG("KotobaBattle clicked\n");
        // #360: the game is its own application. Launch it beside this
        // executable; fall back to the in-process window only when the game
        // binary is missing (an old install whose installer predates the split).
        char selfPath[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, selfPath, MAX_PATH);
        std::string gamePath(selfPath);
        const auto slash = gamePath.find_last_of("\\/");
        gamePath = (slash == std::string::npos ? std::string() : gamePath.substr(0, slash + 1)) + "kotoba_app.exe";
        const auto launched = reinterpret_cast<INT_PTR>(
            ShellExecuteA(nullptr, "open", gamePath.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
        if (launched <= 32)
        {
            LOG_DEBUG("kotoba_app.exe not launchable ({}); hosting in-process\n", launched);
            raiseOverlay(KaiwaMode::KotobaBattle);
        }
        break;
    }
    case kCheckUpdates:
        LOG_DEBUG("Check for Updates clicked\n");
        triggerManualUpdateCheck();
        break;
    case kWriteProfile:
        if (!kaiwaWriteProfile())
        {
            LOG_INFO("Profiler: nothing recorded yet, no report written\n");
        }
        break;
    default:
        break;
    }
}

std::string tooltip(const std::string &status)
{
    // The version belongs here because this is the only place it is visible
    // without opening a window. "Which build am I running?" is the first
    // question any bug report has to answer, and before this the tooltip
    // said "KaiwaLens" and nothing else. Too long for the system's limit,
    // the platform cuts the end - the status - and keeps the version.
    std::string tip = KaiwaUI::Text::fill("tray.tip.title", {{"version", KAIWA_VERSION}});
    if (!status.empty())
    {
        tip += '\n';
        tip += status;
    }
    return tip;
}

} // namespace KaiwaTray

void MinimizeToTray(HWND hWnd)
{
    RECORD_CALL();
    ShowWindow(hWnd, SW_HIDE);
}

void RestoreFromTray(HWND hWnd)
{
    RECORD_CALL();
    ShowWindow(hWnd, SW_RESTORE);
    SetForegroundWindow(hWnd);
}
