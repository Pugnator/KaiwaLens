#include "tour/tour_window.hh"
#include "kaiwa_app.hh"
#include "watch_hearing.hh"
#include "ocr/ocr_manager.hh"
#include "screen_text/session.hh"
#include "tray.hh"
#include "kaiwa/platform/tray.hh"
#include "watch_tuning.hh"
#include "ui_text.hh"
#include "logger/log.hpp"
#include "settings/manager.hh"
#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/hotkeys.hh"
#include "kaiwa/platform/platform.hh"

#include <cstdint>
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
 *   Ctrl+Alt+X screen capture OCR   Ctrl+Alt+D dictionary, Ctrl+Alt+S Watch screenshot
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
std::atomic<bool> g_tuningDismissWanted{false};
std::atomic<bool> g_cardDismissWanted{false};

struct HotkeyDef
{
    int32_t id;
    const char *settingsKey;
    const char *defaultCombo;
    /// A phrase key: what the shortcut does, as the learner reads it. The
    /// log names the key, in English, whatever the interface language.
    const char *description;
};

const HotkeyDef kHotkeys[] = {
    {HOTKEY_CAPTURE_SCREEN, "hotkeys.capture", "Ctrl+Alt+X", KaiwaUI::Text::key("hotkeys.does.capture")},
    {HOTKEY_WATCH, "hotkeys.watch", "Ctrl+Alt+W", KaiwaUI::Text::key("hotkeys.does.watch")},
    {HOTKEY_HEAR, "hotkeys.hear", "Ctrl+Alt+H", KaiwaUI::Text::key("hotkeys.does.hear")},
    {HOTKEY_SCREEN_TEXT, "hotkeys.screen_text", "Ctrl+Alt+C", KaiwaUI::Text::key("hotkeys.does.screen_text")},
    {HOTKEY_DICTIONARY, "hotkeys.dictionary", "Ctrl+Alt+D", KaiwaUI::Text::key("hotkeys.does.dictionary")},
    {HOTKEY_GRAMMAR, "hotkeys.grammar", "Ctrl+Alt+G", KaiwaUI::Text::key("hotkeys.does.grammar")},
    {HOTKEY_WATCH_TUNING, "hotkeys.watch_tuning", "Ctrl+Alt+T", KaiwaUI::Text::key("hotkeys.does.watch_tuning")},
    {HOTKEY_WATCH_SCREENSHOT, "hotkeys.watch_screenshot", "Ctrl+Alt+S",
     KaiwaUI::Text::key("hotkeys.does.watch_screenshot")},
};

std::string hotkeyCombo(const HotkeyDef &hotkey)
{
    const std::string configured = Settings::SettingsManager::get().getString(hotkey.settingsKey, hotkey.defaultCombo);
    const auto parsed = Platform::parseCombo(configured);
    // The old default may still be stored explicitly in an existing config.
    if (hotkey.id == HOTKEY_DICTIONARY && parsed && parsed->modifiers == (Platform::ModCtrl | Platform::ModAlt) &&
        parsed->key == static_cast<Platform::Key>('S'))
    {
        return "Ctrl+Alt+D";
    }
    return configured;
}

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

/// Where the desktop cannot say whether the lookup key is held (Wayland),
/// the lookup is a shortcut of its own, bound only while the mode is on
/// (spec 067 D6). Elsewhere there is nothing to bind.
void syncScreenTextLookupShortcut()
{
    static bool bound = false;
    const bool wanted = Kaiwa::ScreenText::Session::get().on() &&
                        !Platform::Display::modifierHeld(Platform::Display::Modifier::Shift).has_value();
    if (wanted == bound)
    {
        return;
    }
    if (!wanted)
    {
        Platform::Hotkeys::unbind(HOTKEY_SCREEN_TEXT_LOOKUP);
        bound = false;
        return;
    }
    const std::string text =
        Settings::SettingsManager::get().getString("hotkeys.screen_text_lookup_wayland", "Ctrl+Alt+Z");
    const auto parsed = Platform::parseCombo(text);
    if (!parsed || !Platform::Hotkeys::bind(HOTKEY_SCREEN_TEXT_LOOKUP, *parsed))
    {
        LOG_WARN("[screen text] the lookup shortcut {} could not be bound\n", text);
        return;
    }
    bound = true;
    LOG_INFO("[screen text] lookup key: the shortcut {} (this desktop cannot tell when a key is held)\n", text);
}

/// The same for Lens Mode (spec 068 R3): where a held key cannot be read, its
/// shortcut shows the lens and hides it, bound only while the mode is on.
void syncScreenTextLensShortcut()
{
    static bool bound = false;
    const bool wanted = Kaiwa::ScreenText::Session::get().on() &&
                        !Platform::Display::modifierHeld(Platform::Display::Modifier::Alt).has_value();
    if (wanted == bound)
    {
        return;
    }
    if (!wanted)
    {
        Platform::Hotkeys::unbind(HOTKEY_SCREEN_TEXT_LENS);
        bound = false;
        return;
    }
    const std::string text =
        Settings::SettingsManager::get().getString("hotkeys.screen_text_lens_wayland", "Ctrl+Alt+L");
    const auto parsed = Platform::parseCombo(text);
    if (!parsed || !Platform::Hotkeys::bind(HOTKEY_SCREEN_TEXT_LENS, *parsed))
    {
        LOG_WARN("[lens] the lens shortcut {} could not be bound\n", text);
        return;
    }
    bound = true;
    LOG_INFO("[lens] lens key: the shortcut {} (this desktop cannot tell when a key is held)\n", text);
}

void applyDismiss(bool wanted)
{
    Platform::Hotkeys::setDismissActive(wanted || g_tuningDismissWanted.load(std::memory_order_acquire) ||
                                            g_cardDismissWanted.load(std::memory_order_acquire),
                                        HOTKEY_DISMISS);
}

} // namespace

std::vector<HotkeyEntry> hotkeyEntries()
{
    RECORD_CALL();
    std::vector<HotkeyEntry> result;
    for (const auto &hotkey : kHotkeys)
    {
        result.push_back({hotkey.settingsKey, hotkey.description, hotkey.defaultCombo, hotkeyCombo(hotkey)});
    }
    return result;
}

std::vector<std::pair<std::string, std::string>> activeHotkeys()
{
    RECORD_CALL();
    std::vector<std::pair<std::string, std::string>> result;
    for (const auto &hotkey : kHotkeys)
    {
        result.emplace_back(shownShortcut(hotkeyCombo(hotkey)), hotkey.description);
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

void requestWatchTuningDismissHotkey(bool enable)
{
    RECORD_CALL();
    if (g_tuningDismissWanted.exchange(enable, std::memory_order_acq_rel) != enable && listening())
    {
        applyDismiss(g_dismissWanted.load(std::memory_order_acquire));
    }
}

void requestCardDismissHotkey(bool enable)
{
    RECORD_CALL();
    if (g_cardDismissWanted.exchange(enable, std::memory_order_acq_rel) != enable && listening())
    {
        applyDismiss(g_dismissWanted.load(std::memory_order_acquire));
    }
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

void stopHotkeyListener()
{
    RECORD_CALL();
    Platform::Hotkeys::stop();
}

void startHotkeys()
{
    RECORD_CALL();
    Platform::Hotkeys::start();

    int32_t registered = 0;
    for (const auto &hotkey : kHotkeys)
    {
        const std::string combo = hotkeyCombo(hotkey);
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
    if (g_dismissWanted.load(std::memory_order_acquire) || g_cardDismissWanted.load(std::memory_order_acquire))
    {
        applyDismiss(true);
    }
}

namespace
{
/// Drops queued and running text recognition. A build without OCR, and the
/// interface tests, have no OCRManager and nothing to cancel.
void cancelRecognition()
{
#ifdef KAIWA_HAS_PADDLEOCR
    Kaiwa::OCR::OCRManager::get().cancel();
#endif
}

/// Ctrl+Alt+W or Ctrl+Alt+H toggles only the requested session. Both can stay
/// active; a second press of the same hotkey stops that session.
void toggleWatchOrHear(bool hear)
{
    const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    const bool running =
        hear ? kaiwaHearSession.load(std::memory_order_relaxed)
             : kaiwaWatchOn.load(std::memory_order_relaxed) ||
                   (mode == KaiwaMode::WatchSelect && !kaiwaHearSelecting.load(std::memory_order_relaxed));
    LOG_DEBUG("{} mode {}\n", hear ? "Hear" : "Watch", running ? "stopped" : "requested");
    if (running)
    {
        if (hear)
        {
            kaiwaHearSession.store(false, std::memory_order_relaxed);
            kaiwaHearSelecting.store(false, std::memory_order_relaxed);
            KaiwaUI::WatchHearing::end();
            if (kaiwaWatchOn.load(std::memory_order_relaxed))
            {
                stopHearOnly();
                kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
            }
            else
            {
                kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            }
        }
        else
        {
            cancelRecognition();
            kaiwaWatchOn.store(false, std::memory_order_relaxed);
            hideWatchReadingOverlay();
            if (!kaiwaHearSession.load(std::memory_order_relaxed))
            {
                kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            }
        }
        return;
    }
    // Hear's first use: no speech model yet. It is asked for in a popup, and
    // Hear begins when the download is whole (startHearSelection).
    if (hear && !KaiwaUI::WatchHearing::modelReady())
    {
        showSpeechModelPrompt();
        return;
    }
    if (ensureScreenPermission())
    {
        if (!hear)
        {
            cancelRecognition();
        }
        kaiwaHearSelecting.store(hear, std::memory_order_relaxed);
        if (hear)
        {
            kaiwaHearSession.store(true, std::memory_order_relaxed);
        }
        kaiwaCurrentMode.store(KaiwaMode::WatchSelect, std::memory_order_relaxed);
        if (hear)
        {
            // The speech model takes seconds to load: it loads while the area
            // is chosen. After the mode is set, so the Idle clean-up that ends
            // hearing cannot run between the two.
            KaiwaUI::WatchHearing::prepare();
        }
    }
}
} // namespace

void startHearSelection()
{
    RECORD_CALL();
    toggleWatchOrHear(/*hear=*/true);
}

void onHotkeyPressed(int32_t id)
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
        if (kaiwaWatchOn.load(std::memory_order_relaxed))
        {
            // A one-shot capture would take the screen from Watch's own
            // capture loop, and Watch ends only on its own hotkey.
            LOG_INFO("Capture ignored: Watch is on (its hotkey turns it off)\n");
            break;
        }
        if (!ensureScreenPermission())
        {
            break; // macOS: explained, or told where to allow it
        }
        cancelRecognition();
        kaiwaPickWord.store(false, std::memory_order_release);
        kaiwaCurrentMode.store(KaiwaMode::OCR, std::memory_order_relaxed);
        break;
    case HOTKEY_WATCH_TUNING:
        KaiwaUI::WatchTuning::toggle();
        break;
    case HOTKEY_WATCH_SCREENSHOT:
        requestWatchScreenshot();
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
        if (KaiwaUI::WatchTuning::visible())
        {
            KaiwaUI::WatchTuning::close();
            break;
        }
        if (!kaiwaWatchOn.load(std::memory_order_relaxed))
        {
            cancelRecognition();
        }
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
    case HOTKEY_WATCH:
        toggleWatchOrHear(/*hear=*/false);
        break;
    case HOTKEY_HEAR:
        toggleWatchOrHear(/*hear=*/true);
        break;
    case HOTKEY_SCREEN_TEXT_LENS:
        Kaiwa::ScreenText::Session::get().toggleLens(); // spec 068 R3
        break;
    case HOTKEY_SCREEN_TEXT_LOOKUP:
        // Where the desktop does not say where the pointer is (GNOME on
        // Wayland), the learner clicks the word on the capture overlay instead
        // (spec 067 D6; the owner chose this over no lookup, 2026-10-21).
        if (Kaiwa::ScreenText::Session::get().on() && !Kaiwa::ScreenText::Session::get().lookupAtPointer())
        {
            kaiwaPickWord.store(true, std::memory_order_release);
            kaiwaCurrentMode.store(KaiwaMode::OCR, std::memory_order_relaxed);
        }
        break;
    case HOTKEY_SCREEN_TEXT:
        // The learner starts and stops it, and nothing else does (spec 067 D2).
        if (!Kaiwa::ScreenText::Session::get().on() && !ensureScreenPermission())
        {
            break; // macOS: explained, or told where to allow it
        }
        if (!Kaiwa::ScreenText::Session::get().toggle())
        {
            LOG_INFO("Screen text: {}\n", Kaiwa::ScreenText::Session::get().why());
        }
        syncScreenTextLookupShortcut();
        syncScreenTextLensShortcut();
        Kaiwa::Platform::Tray::setActive(Kaiwa::ScreenText::Session::get().on());
        Kaiwa::Platform::Tray::setTooltip(KaiwaTray::tooltip());
        break;
    default:
        break;
    }
}
