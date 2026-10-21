#include "tour/tour_window.hh"
#include <cstdint>
#include <string>
#include "kaiwa/platform/desktop.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/prompt.hh"
#include "settings/manager.hh"
#include "window_identity.hh"
#include "tray.hh"
#include "kaiwa_app.hh"
#include "logger/log.hpp"
#include "ui_tasks.hh"
#include "ui_text.hh"
#include "imgui.h"
#include <GLFW/glfw3.h>
#include "metrics/profiler.hh"
#include "window_show.hh"

#include "screen_text/session.hh"

namespace KaiwaTray
{

namespace
{
/// Menu entry ids: what TrayCommand carries back.
enum Item : int32_t
{
    kSettings = 2,
    kExit = 4,
    kAnki = 5,
    // 6 was Word games, the game's launcher: KaiwaLens alone is the
    // product for now, and the two are to be split (2026-09-27).
    kCheckUpdates = 7,
    // 8 was Write profile now: a developer's tool, not a learner's (the
    // owner, 2026-09-29). The report is still written at exit.
    kRemoveDesktopEntry = 9, ///< Linux AppImage: out of the applications menu (FR-019)
    kInstallDictionaries = 10,
    kShowTour = 11,   ///< The tour, where the learner is in it (spec 031 T039)
    kScreenText = 12, ///< Auto Text Tracking, on or off (spec 067)
    // Lens Mode's layers (spec 068 FR-014), a submenu under Auto Text Tracking.
    kLensFurigana = 13,
    kLensBoundaries = 14,
    kLensFamiliarity = 15,
    kLensGrammar = 16,
    kLensHideKnown = 17,
    kLensMenu = 18 ///< the submenu itself: not a command
};

/// The setting each layer item turns on and off, and its default (contracts/interface.md).
struct LensLayerItem
{
    Item id;
    const char *key;
    const char *setting;
    bool fallback;
};
const LensLayerItem kLensLayerItems[] = {
    {kLensFurigana, "tray.lens.furigana", "ocr.screen_text.lens.furigana", true},
    {kLensBoundaries, "tray.lens.boundaries", "ocr.screen_text.lens.boundaries", true},
    {kLensFamiliarity, "tray.lens.familiarity", "ocr.screen_text.lens.familiarity", true},
    {kLensGrammar, "tray.lens.grammar", "ocr.screen_text.lens.grammar", false},
    {kLensHideKnown, "tray.lens.hide_known", "ocr.screen_text.lens.hide_known_readings", false},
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
    const auto item = [&menu](int32_t id, const char *key)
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
    item(kShowTour, KaiwaUI::Text::key("tray.show_tour"));
    item(kScreenText, KaiwaUI::Text::key("tray.screen_text"));
    menu.items.back().checkable = true;
    menu.items.back().checked = Kaiwa::ScreenText::Session::get().on();
    {
        // What the lens draws, changed without opening Settings (FR-014): the
        // lens reads them again within half a second.
        Kaiwa::Platform::TrayItem lens;
        lens.id = kLensMenu;
        lens.label = KaiwaUI::Text::tr(KaiwaUI::Text::key("tray.lens"));
        auto &settings = Settings::SettingsManager::get();
        for (const LensLayerItem &layer : kLensLayerItems)
        {
            Kaiwa::Platform::TrayItem entry;
            entry.id = layer.id;
            entry.label = KaiwaUI::Text::tr(layer.key);
            entry.checkable = true;
            entry.checked = settings.getBool(layer.setting, layer.fallback);
            lens.submenu.push_back(entry);
        }
        menu.items.push_back(lens);
    }
    item(kSettings, KaiwaUI::Text::key("tray.settings"));
    item(kAnki, KaiwaUI::Text::key("tray.anki"));
    if (appUpdatesOffered())
    {
        item(kCheckUpdates, KaiwaUI::Text::key("tray.check_updates"));
    }
    else if (Kaiwa::Platform::session().packaged)
    {
        item(kCheckUpdates, KaiwaUI::Text::key("tray.updates_store"));
        menu.items.back().enabled = false;
    }
    else if (Kaiwa::Platform::session().system == Kaiwa::Platform::System::Linux)
    {
        // A package is updated by installing the new one (appUpdatesOffered).
        // Said where the learner would look for a check, greyed out.
        item(kCheckUpdates, KaiwaUI::Text::key("tray.updates_from_site"));
        menu.items.back().enabled = false;
    }
    else
    {
        // The macOS developer build is offered nothing (spec 028 FR-015).
        item(kCheckUpdates, KaiwaUI::Text::key("tray.updates_not_offered"));
        menu.items.back().enabled = false;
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

void onCommand(int32_t id)
{
    RECORD_CALL();
    switch (id)
    {
    case kShowTour:
        LOG_DEBUG("Show me around clicked\n");
        Tour::Window::startWhereLeft();
        break;
    case kScreenText:
        onHotkeyPressed(HOTKEY_SCREEN_TEXT); // the same as its shortcut
        break;
    case kLensFurigana:
    case kLensBoundaries:
    case kLensFamiliarity:
    case kLensGrammar:
    case kLensHideKnown:
        for (const LensLayerItem &layer : kLensLayerItems)
        {
            if (layer.id == id)
            {
                auto &settings = Settings::SettingsManager::get();
                settings.setBool(layer.setting, !settings.getBool(layer.setting, layer.fallback));
                KaiwaUI::Tasks::saveSettings();
            }
        }
        break;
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
        // The files go on the Local lane: the UI thread only draws
        // (2026-10-06). What happened is told back on this thread, where
        // the platform's message box has always been.
        KaiwaUI::Tasks::run(
            []
            {
                const bool removed = Kaiwa::Platform::Desktop::remove(kKaiwaDesktopId);
                const std::string error = removed ? std::string() : Kaiwa::Platform::Desktop::lastError();
                LOG_INFO("Desktop entry removal: {}\n", removed ? "done" : error);
                if (removed)
                {
                    // Remembered: the next start must not put it back.
                    auto &settings = Settings::SettingsManager::get();
                    settings.setBool("linux.desktop_entry", false);
                    settings.saveGuarded();
                }
                KaiwaUI::Tasks::post(
                    [removed, error]
                    {
                        Kaiwa::Platform::Prompt::tell(
                            KaiwaUI::Text::tr("common.app_name"),
                            removed ? KaiwaUI::Text::tr("tray.desktop_entry_removed")
                                    : KaiwaUI::Text::fill("tray.desktop_entry_not_removed", {{"reason", error}}),
                            Kaiwa::Platform::Prompt::Kind::Information);
                    });
            });
        break;
    default:
        break;
    }
}

std::string tooltip()
{
    // The version belongs here because this is the only place it is visible
    // without opening a window. "Which build am I running?" is the first
    // question any bug report has to answer, and before this the tooltip
    // said "KaiwaLens" and nothing else. Only the version: the text
    // recognition's status line under it went (owner, 2026-10-07).
    std::string tip = KaiwaUI::Text::fill("tray.tip.title", {{"version", KAIWA_VERSION}});
    if (Kaiwa::ScreenText::Session::get().on())
    {
        tip += '\n';
        tip += KaiwaUI::Text::tr("tray.tip.screen_text_on");
    }
    return tip;
}

} // namespace KaiwaTray
