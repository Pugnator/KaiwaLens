#include "tour/tour_window.hh"
#include "kaiwa_app.hh"
#include "ui_text.hh"
#include "logger/log.hpp"
#include "settings/manager.hh"
#include "kaiwa/platform/hotkeys.hh"
#include "kaiwa/platform/platform.hh"

#include <atomic>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include "metrics/profiler.hh"

/*
 * KaiwaLens's hotkeys: which keys, from settings, and what each one does.
 * Listening for them is the platform's (spec 026 T014: RegisterHotKey on a
 * thread of its own on Windows); a press arrives as a HotkeyPressed event
 * and onHotkeyPressed acts on it on the main thread.
 *
 * Combinations come from settings (hotkeys.*), so they are rebindable by
 * editing config.yml; the settings window displays the active ones. Defaults:
 *   Ctrl+Alt+X screen capture OCR   Ctrl+Alt+S dictionary
 *   Ctrl+Alt+G grammar analysis     Ctrl+Alt+W watch zone toggle
 *
 * Each combination registers independently — one conflict must not disable
 * the others (#283) — and failures are reported to the user via a tray
 * balloon raised by the main thread.
 */

namespace
{
namespace Platform = Kaiwa::Platform;

std::mutex g_failureMutex;
std::vector<std::pair<std::string, std::string>> g_failures; ///< {combo, phrase key}
std::atomic<bool> g_failuresPending{false};
std::atomic<bool> g_dismissWanted{false};
std::atomic<bool> g_tourWanted{false};
std::atomic<int> g_tourPressed{0};

struct HotkeyDef
{
    int id;
    const char *settingsKey;
    const char *defaultCombo;
    /// A phrase key: what the shortcut does, as the learner reads it. The
    /// log names the key, in English, whatever the interface language.
    const char *description;
};

const HotkeyDef kHotkeys[] = {
    {HOTKEY_CAPTURE_SCREEN, "hotkeys.capture", "Ctrl+Alt+X", KaiwaUI::Text::key("hotkeys.does.capture")},
    {HOTKEY_DICTIONARY, "hotkeys.dictionary", "Ctrl+Alt+S", KaiwaUI::Text::key("hotkeys.does.dictionary")},
    {HOTKEY_GRAMMAR, "hotkeys.grammar", "Ctrl+Alt+G", KaiwaUI::Text::key("hotkeys.does.grammar")},
    {HOTKEY_WATCH, "hotkeys.watch", "Ctrl+Alt+W", KaiwaUI::Text::key("hotkeys.does.watch")},
};

void recordFailure(const std::string &combo, const char *description)
{
    Log::get().log(TraceSeverity::warning, "Hotkey {} ({}) unavailable — already registered by another application\n",
                   combo, description);
    {
        std::lock_guard<std::mutex> lock(g_failureMutex);
        g_failures.emplace_back(shownShortcut(combo), description);
    }
    g_failuresPending.store(true, std::memory_order_release);
}

/// The listener is up. Before it is - and in the UI test host, which never
/// starts it - a request is only remembered, and startHotkeys honours it.
bool listening()
{
    return Platform::Hotkeys::state() == Platform::ServiceState::Ready;
}

void applyDismiss(bool wanted)
{
    Platform::Hotkeys::setDismissActive(wanted, HOTKEY_DISMISS);
}

/// The tour's two keys, on only while a step is shown. Read from settings
/// at each switch-on rather than once at start, so a shortcut rebound
/// during the tour is the one the next step names and the one that works
/// (FR-007).
void applyTour(bool wanted)
{
    if (!wanted)
    {
        Platform::Hotkeys::unbind(HOTKEY_TOUR_SKIP);
        Platform::Hotkeys::unbind(HOTKEY_TOUR_LEAVE);
        return;
    }
    const auto &live = Settings::SettingsManager::get();
    const std::pair<int, std::string> keys[] = {
        {HOTKEY_TOUR_SKIP, live.getString("hotkeys.tour_skip", "Ctrl+Alt+N")},
        {HOTKEY_TOUR_LEAVE, live.getString("hotkeys.tour_leave", "Ctrl+Alt+Q")},
    };
    for (const auto &[id, combo] : keys)
    {
        const auto parsed = Platform::parseCombo(combo);
        if (!parsed || !Platform::Hotkeys::bind(id, *parsed))
        {
            // Not fatal: the caption's own buttons still skip and leave.
            LOG_INFO("Focus tour: could not register '{}' - use the buttons on the tour instead\n", combo);
        }
    }
}
} // namespace

std::vector<std::pair<std::string, std::string>> activeHotkeys()
{
    RECORD_CALL();
    std::vector<std::pair<std::string, std::string>> result;
    const auto &settings = Settings::SettingsManager::get();
    for (const auto &hotkey : kHotkeys)
    {
        result.emplace_back(shownShortcut(settings.getString(hotkey.settingsKey, hotkey.defaultCombo)),
                            hotkey.description);
    }
    return result;
}

std::string shownShortcut(const std::string &settingText)
{
    RECORD_CALL();
    if (Kaiwa::Platform::session().system != Kaiwa::Platform::System::MacOS)
    {
        return settingText;
    }
    const auto combo = Kaiwa::Platform::parseCombo(settingText);
    return combo ? Kaiwa::Platform::toMacDisplay(*combo) : settingText;
}

bool takeHotkeyFailures(std::vector<std::pair<std::string, std::string>> &out)
{
    RECORD_CALL();
    if (!g_failuresPending.exchange(false, std::memory_order_acq_rel))
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_failureMutex);
    out = std::move(g_failures);
    g_failures.clear();
    return !out.empty();
}

void requestDismissHotkey(bool enable)
{
    RECORD_CALL();
    if (g_dismissWanted.exchange(enable, std::memory_order_acq_rel) == enable || !listening())
    {
        return;
    }
    applyDismiss(enable);
}

void requestTourHotkeys(bool enable)
{
    RECORD_CALL();
    if (g_tourWanted.exchange(enable, std::memory_order_acq_rel) == enable || !listening())
    {
        return;
    }
    applyTour(enable);
}

TourHotkey takeTourHotkey()
{
    return static_cast<TourHotkey>(g_tourPressed.exchange(0, std::memory_order_acq_rel));
}

void stopHotkeyListener()
{
    RECORD_CALL();
    Platform::Hotkeys::stop();
}

void startHotkeys()
{
    RECORD_CALL();
    Platform::Hotkeys::start();

    const auto &settings = Settings::SettingsManager::get();
    int registered = 0;
    for (const auto &hotkey : kHotkeys)
    {
        const std::string combo = settings.getString(hotkey.settingsKey, hotkey.defaultCombo);
        const auto parsed = Platform::parseCombo(combo);
        if (!parsed)
        {
            Log::get().log(TraceSeverity::warning, "Hotkey setting {} = '{}' is not a valid combination — skipped\n",
                           hotkey.settingsKey, combo);
            continue;
        }
        if (Platform::Hotkeys::bind(hotkey.id, *parsed))
        {
            ++registered;
            LOG_INFO("  {:<14} {}\n", combo, hotkey.description);
            continue;
        }
        recordFailure(combo, hotkey.description);
    }
    if (registered == 0)
    {
        Log::get().log(TraceSeverity::error,
                       "No hotkeys could be registered; KaiwaLens is reachable only from the tray icon\n");
    }

    // A tour or popups that asked before the listener existed: honour the
    // request now rather than waiting for the next one.
    if (g_dismissWanted.load(std::memory_order_acquire))
    {
        applyDismiss(true);
    }
    if (g_tourWanted.load(std::memory_order_acquire))
    {
        applyTour(true);
    }
}

void onHotkeyPressed(int id)
{
    RECORD_CALL();
    // While the tour is open the learner's capture and Watch shortcuts act
    // on its pretend screen: no real capture starts behind it (spec 031
    // FR-011).
    if (Tour::Window::open() && (id == HOTKEY_CAPTURE_SCREEN || id == HOTKEY_WATCH))
    {
        Tour::Window::onShortcut(id);
        return;
    }
    switch (id)
    {
    case HOTKEY_CAPTURE_SCREEN:
        LOG_DEBUG("OCR requested\n");
        if (!ensureScreenPermission())
        {
            break; // macOS: explained, or told where to allow it
        }
        kaiwaCurrentMode.store(KaiwaMode::OCR, std::memory_order_relaxed);
        break;
    case HOTKEY_DICTIONARY:
        LOG_DEBUG("Dictionary lookup requested\n");
        kaiwaCurrentMode.store(KaiwaMode::Dictionary, std::memory_order_relaxed);
        break;
    case HOTKEY_GRAMMAR:
        LOG_DEBUG("Grammar analysis requested\n");
        kaiwaCurrentMode.store(KaiwaMode::GrammarAnalysis, std::memory_order_relaxed);
        break;
    case HOTKEY_DISMISS:
    {
        // Global ESC while result popups are up — dismissal without ever
        // taking focus from the video (#278).
        const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
        if (mode == KaiwaMode::Lookup)
        {
            kaiwaCurrentMode.store(kaiwaLookupReturnMode.load(std::memory_order_relaxed), std::memory_order_relaxed);
        }
        else
        {
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        }
        break;
    }
    case HOTKEY_TOUR_SKIP:
        g_tourPressed.store(static_cast<int>(TourHotkey::Skip), std::memory_order_release);
        break;
    case HOTKEY_TOUR_LEAVE:
        g_tourPressed.store(static_cast<int>(TourHotkey::Leave), std::memory_order_release);
        break;
    case HOTKEY_WATCH:
    {
        // Toggle: exit watch mode from anywhere in its flow (the only exit
        // path that works without giving the popups keyboard focus).
        const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
        const bool watching = mode == KaiwaMode::Watch || mode == KaiwaMode::WatchSelect;
        LOG_DEBUG("Watch mode {}\n", watching ? "stopped" : "requested");
        if (!watching && !ensureScreenPermission())
        {
            break;
        }
        kaiwaCurrentMode.store(watching ? KaiwaMode::Idle : KaiwaMode::WatchSelect, std::memory_order_relaxed);
        break;
    }
    default:
        break;
    }
}
