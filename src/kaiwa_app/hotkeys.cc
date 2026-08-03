#include "kaiwa_app.hpp"
#include "logger/log.hpp"

#include <vector>

/*
 * System-wide hotkey listener
 * Listens for:
 * Ctrl + Alt + X for screen capture OCR
 * Ctrl + Alt + S for dictionary search
 * Ctrl + Alt + G for grammar analysis
 */

void systemHotkeyListener()
{
  struct HotkeyDef
  {
    int id;
    UINT modifiers;
    UINT key;
    const char *description;
  };

  static const HotkeyDef kHotkeys[] = {
      {HOTKEY_CAPTURE_SCREEN, MOD_CONTROL | MOD_ALT, 'X', "Ctrl+Alt+X (screen capture OCR)"},
      {HOTKEY_DICTIONARY, MOD_CONTROL | MOD_ALT, 'S', "Ctrl+Alt+S (dictionary search)"},
      {HOTKEY_GRAMMAR, MOD_CONTROL | MOD_ALT, 'G', "Ctrl+Alt+G (grammar analysis)"},
      {HOTKEY_WATCH, MOD_CONTROL | MOD_ALT, 'W', "Ctrl+Alt+W (watch zone toggle)"},
  };

  // Register each hotkey independently: when another application already owns
  // one combination, the remaining ones must keep working.
  std::vector<int> registered;
  for (const auto &hotkey : kHotkeys)
  {
    if (RegisterHotKey(nullptr, hotkey.id, hotkey.modifiers, hotkey.key))
    {
      registered.push_back(hotkey.id);
      continue;
    }
    Log::get().log(TraceSeverity::warning,
                   "Hotkey {} unavailable — already registered by another application\n",
                   hotkey.description);
  }

  if (registered.empty())
  {
    Log::get().log(TraceSeverity::error,
                   "No hotkeys could be registered; KaiwaLens is reachable only from the tray icon\n");
    return;
  }

  MSG msg;
  DWORD timeout = 1000;
  for (; isAppRunning;)
  {
    if (MsgWaitForMultipleObjects(0, nullptr, FALSE, timeout, QS_ALLINPUT) == WAIT_OBJECT_0)
    {
      while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
      {
        if (msg.message == WM_HOTKEY && msg.wParam == HOTKEY_CAPTURE_SCREEN)
        {
          LOG_DEBUG("OCR requested\n");
          kaiwaCurrentMode.store(KaiwaMode::OCR, std::memory_order_relaxed);
        }

        if (msg.message == WM_HOTKEY && msg.wParam == HOTKEY_DICTIONARY)
        {
          LOG_DEBUG("Dictionary lookup requested\n");
          kaiwaCurrentMode.store(KaiwaMode::Dictionary, std::memory_order_relaxed);
        }

        if (msg.message == WM_HOTKEY && msg.wParam == HOTKEY_GRAMMAR)
        {
          LOG_DEBUG("Grammar analysis requested\n");
          kaiwaCurrentMode.store(KaiwaMode::GrammarAnalysis, std::memory_order_relaxed);
        }

        if (msg.message == WM_HOTKEY && msg.wParam == HOTKEY_WATCH)
        {
          // Toggle: exit watch mode from anywhere in its flow (this is the only
          // exit path that works without giving the popups keyboard focus).
          const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
          if (mode == KaiwaMode::Watch || mode == KaiwaMode::WatchSelect)
          {
            LOG_DEBUG("Watch mode stopped\n");
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
          }
          else
          {
            LOG_DEBUG("Watch mode: select a region\n");
            kaiwaCurrentMode.store(KaiwaMode::WatchSelect, std::memory_order_relaxed);
          }
        }

        DispatchMessage(&msg);
      }
    }
  }

  for (int id : registered)
  {
    UnregisterHotKey(nullptr, id);
  }
  LOG_DEBUG("Hotkey listener stopped\n");
}