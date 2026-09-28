/// @file platform_win32.cc
/// @brief The boundary's lifetime on Windows: the hidden message window and
/// the message pump, moved from kaiwa_app's window.cc, tray.cc and main.cc
/// (spec 026 T013).
///
/// The window is created as it always was ("HiddenTrayWindowClass", never
/// shown); its procedure turns what arrives into Events instead of acting
/// on it, and pump() is the PeekMessage loop main.cc ran every frame.

#include "../common/locations_process.hpp"
#include "kaiwa/platform/platform.hpp"
#include "kaiwa/platform/capture.hpp"
#include "kaiwa/platform/clipboard.hpp"
#include "kaiwa/platform/hotkeys.hpp"
#include "kaiwa/platform/session_lock.hpp"
#include "kaiwa/platform/speech.hpp"
#include "kaiwa/platform/tray.hpp"
#include "win32_internal.hpp"

#include <wtsapi32.h>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
HWND g_window = nullptr;
SessionProfile g_profile;

LRESULT CALLBACK messageProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg)
    {
    case Win32::kTrayMessage:
        Win32::onTrayMessage(hWnd, lParam);
        return 0;
    case WM_CLIPBOARDUPDATE:
        post(ClipboardChanged{});
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (wParam == WTS_SESSION_LOCK)
        {
            post(SessionLocked{});
        }
        else if (wParam == WTS_SESSION_UNLOCK)
        {
            post(SessionUnlocked{});
        }
        return 0;
    case WM_SYSCOMMAND:
        if (wParam == SC_CLOSE)
        {
            Tray::remove();
            DestroyWindow(hWnd);
            return 0;
        }
        if (wParam == SC_MINIMIZE)
        {
            return 0;
        }
        return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    case WM_DESTROY:
        Tray::remove();
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hWnd, uMsg, wParam, lParam);
    }
}
} // namespace

namespace Win32
{
HWND messageWindow()
{
    return g_window;
}

} // namespace Win32

bool init(const Options &options)
{
    g_profile = SessionProfile{};
    g_profile.system = System::Windows;
    g_profile.session = SessionType::Windows;
    g_profile.speech = SpeechEngine::Sapi;
    g_profile.appRegistered = true; // Windows knows an application by its executable

    const wchar_t *className = L"HiddenTrayWindowClass";
    WNDCLASSEXW wcex{};
    wcex.cbSize = sizeof(wcex);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = messageProc;
    wcex.hInstance = GetModuleHandleW(nullptr);
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wcex.lpszClassName = className;
    if (!RegisterClassExW(&wcex))
    {
        LOG_INFO("Platform: the message window's class was refused (error {})\n", GetLastError());
        return false;
    }
    g_window = CreateWindowExW(0, className, L"Hidden Window", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 300,
                               200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (g_window == nullptr)
    {
        LOG_INFO("Platform: the message window was not created (error {})\n", GetLastError());
        return false;
    }
    LOG_INFO("Platform: {} on Windows\n", options.appId);
    return true;
}

const SessionProfile &session()
{
    return g_profile;
}

std::vector<ServiceChoice> services()
{
    const auto fixed = [](const char *service, const char *implementation)
    { return ServiceChoice{service, implementation, ServiceState::Ready, {}}; };
    // Hotkeys, the tray and the two watchers are ready once the application
    // starts them; `--log-session` starts none.
    const auto started = [](const char *service, const char *implementation, ServiceState state)
    { return ServiceChoice{service, implementation, state, state == ServiceState::Ready ? "" : "not started"}; };
    return {
        started("Hotkeys", "win32-registerhotkey", Hotkeys::state()),
        {"ScreenCapture", "gdi-bitblt", ScreenCapture::state(), {}},
        fixed("Overlay", "win32"),
        fixed("Display", "win32"),
        started("Tray", "shell-notifyicon", Tray::state()),
        started("Clipboard", "win32-listener", Clipboard::state()),
        started("SessionLock", "wtsapi", SessionLock::state()),
        {"Speech", "sapi", Speech::state(), Speech::reason()},
        fixed("Locale", "win32-nls"),
        fixed("Instance", "named-mutex"),
        fixed("Process", "win32"),
        fixed("Prompt", "messagebox"),
        // Spec 027: the known folders, except in a build tree.
        fixed("Locations", Locations::processLocationInputs("KaiwaLens").devBuild ? "build-tree" : "known-folders"),
        fixed("Icon", "exe-resource"),
    };
}

void pump()
{
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
    {
        if (msg.message == WM_QUIT)
        {
            post(QuitRequested{});
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void shutdown()
{
    Tray::remove();
    if (g_window != nullptr)
    {
        WTSUnRegisterSessionNotification(g_window);
        RemoveClipboardFormatListener(g_window);
    }
}

} // namespace Kaiwa::Platform
