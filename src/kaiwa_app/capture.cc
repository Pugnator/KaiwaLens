#include <windows.h>
#include <string>
#include <iostream>
#include "logger/log.hpp"
#include <string>
#include <vector>
#include <codecvt>

extern HHOOK g_mouseHook;

LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam)
{
  if (nCode == HC_ACTION)
  {
    const MSLLHOOKSTRUCT *ms = reinterpret_cast<MSLLHOOKSTRUCT *>(lParam);

    if (wParam == WM_LBUTTONDOWN)
    {
      /// std::wcout << L"LBTN DOWN  @ (" << ms->pt.x << L"," << ms->pt.y << L")\n";
    }
    else if (wParam == WM_LBUTTONUP)
    {
      // std::wcout << L"LBTN UP    @ (" << ms->pt.x << L"," << ms->pt.y << L")\n";
    }
    // (Optional) also available: WM_LBUTTONDBLCLK, WM_RBUTTONDOWN/UP, WM_MBUTTONDOWN/UP, WM_MOUSEWHEEL, etc.
  }
  return CallNextHookEx(g_mouseHook, nCode, wParam, lParam);
}

std::wstring getClipboardText()
{
  if (!OpenClipboard(nullptr))
  {
    LOG_DEBUG("Failed to open clipboard\n");
    return L"";
  }

  HANDLE hData = GetClipboardData(CF_UNICODETEXT);
  if (hData == nullptr)
  {
    CloseClipboard();
    return L"";
  }

  wchar_t *pszText = static_cast<wchar_t *>(GlobalLock(hData));
  if (pszText == nullptr)
  {
    LOG_DEBUG("Failed to lock clipboard data\n");
    CloseClipboard();
    return L"";
  }

  std::wstring utf16_text(pszText);
  GlobalUnlock(hData);
  CloseClipboard();

  return utf16_text;
}
