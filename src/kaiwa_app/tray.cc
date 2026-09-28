#include <string>
#include "kaiwa/platform/desktop.hpp"
#include "kaiwa/platform/prompt.hpp"
#include "settings/manager.hpp"
#include "window_identity.hpp"
#include "tray.hpp"
#include "kaiwa_app.hpp"
#include "kaiwa_runtime.hpp"
#include "logger/log.hpp"
#include "ui_text.hpp"
#include "imgui.h"
#include <GLFW/glfw3.h>
#include "metrics/profiler.hpp"
#include "window_show.hpp"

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
    // 6 was Word games, the game's launcher: KaiwaLens alone is the
    // product for now, and the two are to be split (2026-09-27).
    kCheckUpdates = 7,
    kWriteProfile = 8,
    kRemoveDesktopEntry = 9, ///< Linux AppImage: out of the applications menu (FR-019)
    kInstallDictionaries = 10
};

void raiseOverlay(KaiwaMode mode)
{
    kaiwaCurrentMode.store(mode, std::memory_order_relaxed);
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    restoreAndShow(overlayWindow);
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
    if (dictionaryState() != DictionaryState::Ready)
    {
        // First, and only while it is needed: the way back to the setup
        // screen once it was put off, which the capture toast points at.
        item(kInstallDictionaries, KaiwaUI::Text::key("tray.install_dictionaries"));
    }
    item(kSettings, KaiwaUI::Text::key("tray.settings"));
    item(kAnki, KaiwaUI::Text::key("tray.anki"));
    item(kCheckUpdates, KaiwaUI::Text::key("tray.check_updates"));
    if (Kaiwa::Metrics::enabled())
    {
        // The timing report without quitting: profiling is on by default,
        // and this is how a session gets read.
        item(kWriteProfile, KaiwaUI::Text::key("tray.write_profile"));
    }
    if (Kaiwa::Platform::Desktop::applies() && Settings::SettingsManager::get().getBool("linux.desktop_entry", true))
    {
        // What the package put in the applications menu on its first start
        // can be taken out again (spec 026 FR-019).
        item(kRemoveDesktopEntry, KaiwaUI::Text::key("tray.remove_desktop_entry"));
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
    case kCheckUpdates:
        LOG_DEBUG("Check for Updates clicked\n");
        triggerManualUpdateCheck();
        break;
    case kInstallDictionaries:
        LOG_DEBUG("Install the dictionaries clicked\n");
        reopenFirstRunSetup();
        raiseOverlay(KaiwaMode::FirstRun);
        break;
    case kRemoveDesktopEntry:
    {
        const bool removed = Kaiwa::Platform::Desktop::remove(kKaiwaDesktopId);
        LOG_INFO("Desktop entry removal: {}\n", removed ? "done" : Kaiwa::Platform::Desktop::lastError());
        if (removed)
        {
            // Remembered: the next start must not put it back.
            auto &settings = Settings::SettingsManager::get();
            settings.setBool("linux.desktop_entry", false);
            settings.save();
        }
        Kaiwa::Platform::Prompt::tell(KaiwaUI::Text::tr("common.app_name"),
                                      removed
                                          ? KaiwaUI::Text::tr("tray.desktop_entry_removed")
                                          : KaiwaUI::Text::fill("tray.desktop_entry_not_removed",
                                                                {{"reason", Kaiwa::Platform::Desktop::lastError()}}),
                                      Kaiwa::Platform::Prompt::Kind::Information);
        break;
    }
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
