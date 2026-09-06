#include <windows.h>
#include <shellapi.h>
#include <string>
#include "rc.hpp"
#include "kaiwa_app.hpp"
#include "logger/log.hpp"
#include "kaiwa_snippet.hpp"
#include <iostream>
#include "imgui.h"
#include <GLFW/glfw3.h>
#include "metrics/profiler.hpp"

NOTIFYICONDATA nid;

LRESULT CALLBACK WindowProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    RECORD_CALL();
    switch (uMsg)
    {
    case WM_DESTROY:
        Shell_NotifyIcon(NIM_DELETE, &nid);
        PostQuitMessage(0);
        break;
    case WM_TRAYICON:
        switch (lParam)
        {
        case WM_LBUTTONDOWN:
            LOG_DEBUG("Tray icon clicked\n");
            break;
        case WM_LBUTTONDBLCLK:
            LOG_DEBUG("Tray icon double clicked\n");
            break;
        case WM_RBUTTONDOWN:
            LOG_DEBUG("Tray icon right button clicked\n");
            {
                POINT curPoint;
                GetCursorPos(&curPoint);
                SetForegroundWindow(hWnd);
                HMENU hMenu = CreatePopupMenu();
                if (hMenu)
                {
                    InsertMenu(hMenu, -1, MF_BYPOSITION | MF_STRING, 2, "Settings");
                    InsertMenu(hMenu, -1, MF_BYPOSITION | MF_STRING, 5, "Anki Deck Browser");
                    InsertMenu(hMenu, -1, MF_BYPOSITION | MF_STRING, 6, "Word games");
                    InsertMenu(hMenu, -1, MF_BYPOSITION | MF_STRING, 7, "Check for Updates");
                    InsertMenu(hMenu, -1, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
                    InsertMenu(hMenu, -1, MF_BYPOSITION | MF_STRING, 4, "Exit");
                    UINT clicked =
                        TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, curPoint.x, curPoint.y, 0, hWnd, nullptr);
                    switch (clicked)
                    {
                    case 2:
                        LOG_DEBUG("Settings clicked\n");
                        kaiwaCurrentMode.store(KaiwaMode::Settings, std::memory_order_relaxed);
                        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
                        glfwRestoreWindow(overlayWindow);
                        glfwFocusWindow(overlayWindow);
                        break;
                    case 4:
                        LOG_DEBUG("Exit clicked\n");
                        isAppRunning = false;
                        break;
                    case 5:
                        LOG_DEBUG("Anki Deck Browser clicked\n");
                        kaiwaCurrentMode.store(KaiwaMode::AnkiDeckBrowser, std::memory_order_relaxed);
                        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
                        glfwRestoreWindow(overlayWindow);
                        glfwFocusWindow(overlayWindow);
                        break;
                    case 6:
                    {
                        LOG_DEBUG("KotobaBattle clicked\n");
                        // #360: the game is its own application. Launch it
                        // beside this executable; fall back to the in-process
                        // window only when the game binary is missing (an
                        // old install whose installer predates the split).
                        char selfPath[MAX_PATH] = {};
                        GetModuleFileNameA(nullptr, selfPath, MAX_PATH);
                        std::string gamePath(selfPath);
                        const auto slash = gamePath.find_last_of("\\/");
                        gamePath = (slash == std::string::npos ? std::string() : gamePath.substr(0, slash + 1)) +
                                   "kotoba_app.exe";
                        const auto launched = reinterpret_cast<INT_PTR>(
                            ShellExecuteA(nullptr, "open", gamePath.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
                        if (launched <= 32)
                        {
                            LOG_DEBUG("kotoba_app.exe not launchable ({}); hosting in-process\n", launched);
                            kaiwaCurrentMode.store(KaiwaMode::KotobaBattle, std::memory_order_relaxed);
                            glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
                            glfwRestoreWindow(overlayWindow);
                            glfwFocusWindow(overlayWindow);
                        }
                        break;
                    }
                    case 7:
                        LOG_DEBUG("Check for Updates clicked\n");
                        triggerManualUpdateCheck();
                        break;
                    default:
                        break;
                    }

                    DestroyMenu(hMenu);
                }
            }
            break;
        default:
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
        }
        break;
    case WM_CLIPBOARDUPDATE:
    {
        std::wstring text = getClipboardText();
        if (text.empty())
        {
            break;
        }
        SnippetProcessor::get().addSnippet(text);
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
        break;
    default:
        return DefWindowProc(hWnd, uMsg, wParam, lParam);
    }

    return 0;
}

void MinimizeToTray(HWND hWnd)
{
    RECORD_CALL();
    ShowWindow(hWnd, SW_HIDE);
}

void RestoreFromTray(HWND hWnd)
{
    RECORD_CALL();
    // Shell_NotifyIcon(NIM_DELETE, &nid);
    ShowWindow(hWnd, SW_RESTORE);
    SetForegroundWindow(hWnd);
}