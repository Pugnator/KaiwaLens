/// @file clipboard_win32.cc
/// @brief Clipboard changes and text on Windows, moved from kaiwa_app's
/// capture.cc and main.cc (spec 026 T019).

#include "kaiwa/platform/clipboard.hpp"
#include "win32_internal.hpp"

#include "logger/log.hpp"

namespace Kaiwa::Platform::Clipboard
{

namespace
{
bool g_watching = false;
}

void watch(bool on)
{
    HWND window = Win32::messageWindow();
    if (window == nullptr || on == g_watching)
    {
        return;
    }
    if (on)
    {
        g_watching = AddClipboardFormatListener(window) != FALSE;
        LOG_DEBUG(g_watching ? "Clipboard listener added\n" : "Failed to add clipboard listener\n");
    }
    else
    {
        RemoveClipboardFormatListener(window);
        g_watching = false;
    }
}

std::string text()
{
    if (!OpenClipboard(nullptr))
    {
        LOG_DEBUG("Failed to open clipboard\n");
        return {};
    }
    std::string out;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT); data != nullptr)
    {
        if (const auto *wide = static_cast<const wchar_t *>(GlobalLock(data)); wide != nullptr)
        {
            out = Win32::narrow(wide);
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return out;
}

ServiceState state()
{
    return g_watching ? ServiceState::Ready : ServiceState::Unavailable;
}

} // namespace Kaiwa::Platform::Clipboard
