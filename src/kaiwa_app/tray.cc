#include <windows.h>
#include "rc.hpp"
#include "kaiwa_app.hpp"
#include "logger/log.hpp"
#include "kaiwa_snippet.hpp"
#include <iostream>
#include "imgui.h"

NOTIFYICONDATA nid;

LRESULT CALLBACK WindowProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
  switch (uMsg)
  {
  case WM_DESTROY:
    Shell_NotifyIcon(NIM_DELETE, &nid);
    PostQuitMessage(0);
    break;
  case WM_TRAYICON:
    switch (lParam)
    {
    case WM_LBUTTONDBLCLK:
    LOG_DEBUG("Tray icon double clicked\n");
      break;
    }
    break;
  case WM_SYSCOMMAND:
    switch (wParam)
    {
    case SC_MINIMIZE:
      break;
    case SC_CLOSE:
      Shell_NotifyIcon(NIM_DELETE, &nid);
      DestroyWindow(hWnd);
      break;
    default:
      return DefWindowProc(hWnd, uMsg, wParam, lParam);
      break;
    }
    break;
  case WM_CLIPBOARDUPDATE:
  {
    std::wstring text = getClipboardText();
    if (text.empty())
    {
      break;
    }
    KaiwaSnippetProcessor::get().addSnippet(text);
    break;
  }
  case WM_WTSSESSION_CHANGE:
    switch (wParam)
    {
    case WTS_SESSION_LOCK:
      LOG_DEBUG("Session locked\n");
      break;
    case WTS_SESSION_UNLOCK:
    LOG_DEBUG("Session unlocked\n");
      break;
    }
  default:
    return DefWindowProc(hWnd, uMsg, wParam, lParam);
    break;
  }

  return 0;
}

void MinimizeToTray(HWND hWnd)
{
  ShowWindow(hWnd, SW_HIDE);
}

void RestoreFromTray(HWND hWnd)
{
  // Shell_NotifyIcon(NIM_DELETE, &nid);
  ShowWindow(hWnd, SW_RESTORE);
  SetForegroundWindow(hWnd);
}