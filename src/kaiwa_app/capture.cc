#include <windows.h>
#include <string>
#include <iostream>
#include "logger/log.hpp"
#include <windows.h>
#include <string>
#include <vector>
#include <codecvt>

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
 
  std::wstring utf16_text(pszText); // Read UTF-16 string from the clipboard
  GlobalUnlock(hData);
  CloseClipboard();

  return utf16_text;
}
