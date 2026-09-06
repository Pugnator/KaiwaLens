#include "kaiwa_app.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include "metrics/profiler.hpp"

/*
 * System-wide hotkey listener.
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
std::mutex g_failureMutex;
std::string g_failureText;
std::atomic<bool> g_failuresPending{false};
std::atomic<DWORD> g_listenerThreadId{0};
std::atomic<bool> g_dismissWanted{false};

struct HotkeyDef
{
    int id;
    const char *settingsKey;
    const char *defaultCombo;
    const char *description;
};

const HotkeyDef kHotkeys[] = {
    {HOTKEY_CAPTURE_SCREEN, "hotkeys.capture", "Ctrl+Alt+X", "screen capture OCR"},
    {HOTKEY_DICTIONARY, "hotkeys.dictionary", "Ctrl+Alt+S", "dictionary search"},
    {HOTKEY_GRAMMAR, "hotkeys.grammar", "Ctrl+Alt+G", "grammar analysis"},
    {HOTKEY_WATCH, "hotkeys.watch", "Ctrl+Alt+W", "watch zone toggle"},
};

/// Parse "Ctrl+Alt+X" / "Shift+F5" into RegisterHotKey arguments.
/// @return false when the combination is malformed or has no key.
bool parseCombo(const std::string &combo, UINT &modifiers, UINT &key)
{
    modifiers = 0;
    key = 0;

    std::string token;
    auto consume = [&](const std::string &raw)
    {
        std::string lowered;
        for (char c : raw)
        {
            if (!std::isspace(static_cast<unsigned char>(c)))
            {
                lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
        }
        if (lowered.empty())
        {
            return;
        }
        if (lowered == "ctrl" || lowered == "control")
        {
            modifiers |= MOD_CONTROL;
        }
        else if (lowered == "alt")
        {
            modifiers |= MOD_ALT;
        }
        else if (lowered == "shift")
        {
            modifiers |= MOD_SHIFT;
        }
        else if (lowered == "win")
        {
            modifiers |= MOD_WIN;
        }
        else if (lowered.size() == 1 && std::isalnum(static_cast<unsigned char>(lowered[0])))
        {
            key = static_cast<UINT>(std::toupper(static_cast<unsigned char>(lowered[0])));
        }
        else if (lowered.size() >= 2 && lowered[0] == 'f')
        {
            const int number = std::atoi(lowered.c_str() + 1);
            if (number >= 1 && number <= 24)
            {
                key = VK_F1 + static_cast<UINT>(number - 1);
            }
        }
    };

    for (char c : combo)
    {
        if (c == '+')
        {
            consume(token);
            token.clear();
        }
        else
        {
            token.push_back(c);
        }
    }
    consume(token);

    return key != 0;
}

void recordFailure(const std::string &combo, const char *description)
{
    Log::get().log(TraceSeverity::warning, "Hotkey {} ({}) unavailable — already registered by another application\n",
                   combo, description);
    {
        std::lock_guard<std::mutex> lock(g_failureMutex);
        if (!g_failureText.empty())
        {
            g_failureText += "\n";
        }
        g_failureText += combo;
        g_failureText += " (";
        g_failureText += description;
        g_failureText += ")";
    }
    g_failuresPending.store(true, std::memory_order_release);
}
} // namespace

std::vector<std::pair<std::string, std::string>> activeHotkeys()
{
    RECORD_CALL();
    std::vector<std::pair<std::string, std::string>> result;
    const auto &settings = Settings::SettingsManager::get();
    for (const auto &hotkey : kHotkeys)
    {
        result.emplace_back(settings.getString(hotkey.settingsKey, hotkey.defaultCombo), hotkey.description);
    }
    return result;
}

bool takeHotkeyFailures(std::string &out)
{
    RECORD_CALL();
    if (!g_failuresPending.exchange(false, std::memory_order_acq_rel))
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_failureMutex);
    out = g_failureText;
    g_failureText.clear();
    return !out.empty();
}

void requestDismissHotkey(bool enable)
{
    RECORD_CALL();
    if (g_dismissWanted.exchange(enable, std::memory_order_acq_rel) == enable)
    {
        return;
    }
    // Wake the listener so it syncs registration (it blocks on INFINITE).
    const DWORD threadId = g_listenerThreadId.load(std::memory_order_acquire);
    if (threadId != 0)
    {
        PostThreadMessageW(threadId, WM_KAIWA_SYNC_DISMISS, 0, 0);
    }
}

void stopHotkeyListener()
{
    RECORD_CALL();
    const DWORD threadId = g_listenerThreadId.load(std::memory_order_acquire);
    if (threadId != 0)
    {
        PostThreadMessageW(threadId, WM_QUIT, 0, 0);
    }
}

void systemHotkeyListener()
{
    RECORD_CALL();
    g_listenerThreadId.store(GetCurrentThreadId(), std::memory_order_release);

    const auto &settings = Settings::SettingsManager::get();
    std::vector<int> registered;

    for (const auto &hotkey : kHotkeys)
    {
        const std::string combo = settings.getString(hotkey.settingsKey, hotkey.defaultCombo);
        UINT modifiers = 0;
        UINT key = 0;
        if (!parseCombo(combo, modifiers, key))
        {
            Log::get().log(TraceSeverity::warning, "Hotkey setting {} = '{}' is not a valid combination — skipped\n",
                           hotkey.settingsKey, combo);
            continue;
        }
        if (RegisterHotKey(nullptr, hotkey.id, modifiers, key))
        {
            registered.push_back(hotkey.id);
            LOG_INFO("  {:<14} {}\n", combo, hotkey.description);
            continue;
        }
        recordFailure(combo, hotkey.description);
    }

    if (registered.empty())
    {
        Log::get().log(TraceSeverity::error,
                       "No hotkeys could be registered; KaiwaLens is reachable only from the tray icon\n");
        return;
    }

    // Block until a message arrives — no periodic wakeups. Shutdown posts
    // WM_QUIT via stopHotkeyListener().
    MSG msg;
    bool quit = false;
    bool dismissRegistered = false;
    auto syncDismissHotkey = [&dismissRegistered]()
    {
        const bool wanted = g_dismissWanted.load(std::memory_order_acquire);
        if (wanted == dismissRegistered)
        {
            return;
        }
        if (wanted)
        {
            dismissRegistered = RegisterHotKey(nullptr, HOTKEY_DISMISS, 0, VK_ESCAPE) != FALSE;
        }
        else
        {
            UnregisterHotKey(nullptr, HOTKEY_DISMISS);
            dismissRegistered = false;
        }
    };

    while (!quit && isAppRunning)
    {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, INFINITE, QS_ALLINPUT);
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                quit = true;
                break;
            }

            if (msg.message == WM_KAIWA_SYNC_DISMISS)
            {
                syncDismissHotkey();
                continue;
            }

            if (msg.message == WM_HOTKEY)
            {
                switch (msg.wParam)
                {
                case HOTKEY_CAPTURE_SCREEN:
                    LOG_DEBUG("OCR requested\n");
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
                        kaiwaCurrentMode.store(kaiwaLookupReturnMode.load(std::memory_order_relaxed),
                                               std::memory_order_relaxed);
                    }
                    else
                    {
                        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
                    }
                    break;
                }
                case HOTKEY_WATCH:
                {
                    // Toggle: exit watch mode from anywhere in its flow (the only exit
                    // path that works without giving the popups keyboard focus).
                    const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
                    const bool watching = mode == KaiwaMode::Watch || mode == KaiwaMode::WatchSelect;
                    LOG_DEBUG("Watch mode {}\n", watching ? "stopped" : "requested");
                    kaiwaCurrentMode.store(watching ? KaiwaMode::Idle : KaiwaMode::WatchSelect,
                                           std::memory_order_relaxed);
                    break;
                }
                default:
                    break;
                }
            }

            DispatchMessage(&msg);
        }
    }

    if (dismissRegistered)
    {
        UnregisterHotKey(nullptr, HOTKEY_DISMISS);
    }
    for (int id : registered)
    {
        UnregisterHotKey(nullptr, id);
    }
    LOG_DEBUG("Hotkey listener stopped\n");
}
