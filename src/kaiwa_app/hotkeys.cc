#include "kaiwa_app.hpp"
#include "logger/log.hpp"

/*
 * System-wide hotkey listener
 * Listens for:
 * Ctrl + Alt + X for screen capture OCR
 * Ctrl + Alt + S for dictionary search
 * Ctrl + Alt + G for grammar analysis
 */

void systemHotkeyListener()
{
  if (!RegisterHotKey(nullptr, HOTKEY_CAPTURE_SCREEN, MOD_CONTROL | MOD_ALT, 'X'))
  {
    LOG_DEBUG("Failed to register hotkey!\n");
    return;
  }

  if (!RegisterHotKey(nullptr, HOTKEY_DICTIONARY, MOD_CONTROL | MOD_ALT, 'S'))
  {
    LOG_DEBUG("Failed to register hotkey!\n");
    return;
  }

  if (!RegisterHotKey(nullptr, HOTKEY_GRAMMAR, MOD_CONTROL | MOD_ALT, 'G'))
  {
    LOG_DEBUG("Failed to register grammar hotkey!\n");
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

        DispatchMessage(&msg);
      }
    }
  }

  UnregisterHotKey(nullptr, HOTKEY_CAPTURE_SCREEN);
  UnregisterHotKey(nullptr, HOTKEY_DICTIONARY);
  UnregisterHotKey(nullptr, HOTKEY_GRAMMAR);
  LOG_DEBUG("Hotkey listener stopped\n");
}