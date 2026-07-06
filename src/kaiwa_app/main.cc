#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include <stdio.h>
#include <thread>
#include <iostream>
#include <csignal>

#ifdef _WIN32_WINNT
#undef _WIN32_WINNT
#endif
#define _WIN32_WINNT 0x0600

#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include <Windows.h>
#include <Shellapi.h>
#include <Wtsapi32.h>
#include "rc.hpp"
#include "logger/log.hpp"
#include "kaiwalens.hpp"
#include <gdiplus.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include "kaiwa_snippet.hpp"
#include "kaiwa_app.hpp"
#include <nihongo/kotoba_battle.hpp>

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#include "settings/manager.hpp"
#endif

#define INCBIN_PREFIX font_
#include "../kaiwa_core/cpp/incbin.h"

INCBIN(FontNotoSans, "fonts/NotoSansJP-Regular.ttf");

HHOOK g_mouseHook = nullptr;
LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);

// https://paddleocr.bj.bcebos.com/PP-OCRv3/multilingual/Multilingual_PP-OCRv3_det_infer.tar

namespace
{
  using json = nlohmann::json;

  void SignalHandler(int signum)
  {
    LOG_DEBUG("Signal received: {}\n", signum);
    isAppRunning = false;
    glfwSetWindowShouldClose(overlayWindow, GLFW_TRUE);
    UnhookWindowsHookEx(g_mouseHook);
    glfwPostEmptyEvent();
  }

  static void glfw_error_callback(int error, const char *description)
  {
    LOG_DEBUG("Glfw Error {}: {}\n", error, description);
  }
}

// int WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
int main()
{
  Log::get().configure(TraceType::console);
  Log::get().set_level(TraceSeverity::debug);
  HWND mainHhiddenWindow = CreateHiddenWindow();
  if (mainHhiddenWindow == nullptr)
  {
    LOG_DEBUG("Window creation failed.\n");
    return 0;
  }

  if (!WTSRegisterSessionNotification(mainHhiddenWindow, NOTIFY_FOR_ALL_SESSIONS))
  {
    return 1;
  }

  if (AddClipboardFormatListener(mainHhiddenWindow))
  {
    LOG_DEBUG("Clipboard listener added\n");
  }
  else
  {
    LOG_DEBUG("Failed to add clipboard listener\n");
  }

  std::thread hotkeyThread(systemHotkeyListener);
  hotkeyThread.detach();

  LOG_INFO("=== KaiwaLens Hotkeys ===\n");
  LOG_INFO("  Ctrl+Alt+X   Screen capture OCR\n");
  LOG_INFO("  Shift+C      Copy selection & look up\n");
  LOG_INFO("  Ctrl+Alt+S   Dictionary search\n");
  LOG_INFO("  Ctrl+Alt+G   Grammar analysis\n");
  LOG_INFO("=========================\n");

  ULONG_PTR gdiplusToken;
  Gdiplus::GdiplusStartupInput gdiplusStartupInput;
  Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);
  glfwSetErrorCallback(glfw_error_callback);
  if (!glfwInit())
    return 1;

  overlayWindow = captureOverlayInit();

  HICON hIcon = LoadIcon(GetModuleHandle(nullptr), MAKEINTRESOURCE(AppIcon));
  SendMessage(glfwGetWin32Window(overlayWindow), WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
  nid.cbSize = sizeof(NOTIFYICONDATA);
  nid.hWnd = mainHhiddenWindow;
  nid.uID = 1;
  nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  nid.uCallbackMessage = WM_TRAYICON;
  nid.hIcon = hIcon;
  strcpy(nid.szTip, "KaiwaLens");
  Shell_NotifyIcon(NIM_ADD, &nid);

  if (!gladLoadGL())
  {
    LOG_DEBUG("Failed to initialize OpenGL loader!\n");
    return 1;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui_ImplOpenGL3_Init("#version 330");

  // FONTS
  ImGuiIO &io = ImGui::GetIO();
  io.Fonts->Clear();
  ImVector<ImWchar> ranges;
  ImFontGlyphRangesBuilder builder;
  builder.AddRanges(io.Fonts->GetGlyphRangesJapanese());
  builder.BuildRanges(&ranges);
  std::vector<BYTE> fontData(font_FontNotoSansSize);
  std::copy(font_FontNotoSansData, font_FontNotoSansData + font_FontNotoSansSize, fontData.begin());
  ImFontConfig fontCfg;
  fontCfg.FontDataOwnedByAtlas = false; // vector is the sole owner; ImGui must not free this pointer
  io.Fonts->AddFontFromMemoryTTF(reinterpret_cast<void *>(fontData.data()), font_FontNotoSansSize, 21.0f, &fontCfg, ranges.Data)->Scale = 2.0f;

  // Text selection

  g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, GetModuleHandleW(nullptr), 0);
  if (g_mouseHook == nullptr)
  {
    LOG_DEBUG("Failed to set event hook\n");
  }
  else
  {
    LOG_DEBUG("Event hook set successfully\n");
  }

  // OPENGLFW

  ImGui_ImplGlfw_InitForOpenGL(overlayWindow, true);
  glfwMakeContextCurrent(overlayWindow);

  // THREADS — OCR engine
#ifdef KAIWA_HAS_PADDLEOCR
  {
    auto &sm = Settings::SettingsManager::get();
    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
    ocrMgr.setCompletionCallback([]()
                                 { kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed); });
    ocrMgr.start(sm);
    LOG_INFO("OCR engine: {} (loading in background)\n",
             ocrMgr.engineName());

    // Update tray tooltip with OCR engine status
    {
      std::string tip = "KaiwaLens - OCR: ";
      if (ocrMgr.isReady())
      {
        tip += ocrMgr.engineName() + " ready";
      }
      else
      {
        tip += "unavailable";
      }
      // Truncate to NOTIFYICONDATA szTip limit (128 chars)
      if (tip.size() >= sizeof(nid.szTip))
        tip.resize(sizeof(nid.szTip) - 1);
      strncpy(nid.szTip, tip.c_str(), sizeof(nid.szTip) - 1);
      nid.szTip[sizeof(nid.szTip) - 1] = '\0';
      Shell_NotifyIcon(NIM_MODIFY, &nid);
    }
  }
#else
  std::thread poller(ocrProcessorThread);
  poller.detach();
#endif
  // Pre-initialize SnippetProcessor so first OCR click doesn't stall.
  SnippetProcessor::get();

  // Check for application updates in the background.
  startBackgroundUpdateCheck();

  std::signal(SIGTERM, SignalHandler);
  std::signal(SIGINT, SignalHandler);
  MinimizeToTray(glfwGetWin32Window(overlayWindow));

  // MAIN LOOP
  LOG_DEBUG("Entering main loop...\n");
  while (isAppRunning)
  {
    MSG msg;
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
    {
      if (msg.message == WM_QUIT)
      {
        isAppRunning = false;
        break;
      }
      TranslateMessage(&msg);
      DispatchMessage(&msg);
    }
    if (!isAppRunning)
      break;

    glfwPollEvents();

    // Handle OS close request (X button on decorated window, Alt+F4, etc.)
    // Clear the flag and return to Idle rather than exiting the app.
    if (glfwWindowShouldClose(overlayWindow))
    {
      glfwSetWindowShouldClose(overlayWindow, GLFW_FALSE);
      glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
      glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
      kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    }

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::OCR)
    {
      drawOCR_UI();
    }

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::OCR_result)
    {
      drawOCR_Results();
    }

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
    {
      drawKaiwa_wordInfoWindow();
    }

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Dictionary)
    {
      drawKaiwa_dictionaryWindow();
    }

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Settings)
    {
      drawKaiwa_settingsWindow();
    }

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::GrammarAnalysis)
    {
      drawKaiwa_grammarWindow();
    }

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::AnkiDeckBrowser)
    {
      drawKaiwa_ankiDeckWindow();
    }

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::KotobaBattle)
    {
      drawKaiwa_kotobaBattleWindow();
    }

    // Always render update prompt overlay (mode-independent)
    drawKaiwa_appUpdatePrompt();

    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle)
    {
      destroyOcrPopups();
      if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
      {
        glfwSetWindowOpacity(overlayWindow, 0.0f);
      }
    }

    glfwSwapBuffers(overlayWindow);
  }

  LOG_DEBUG("Cleaning up...\n");

  // Destroy any remaining OCR popup windows before teardown.
  destroyOcrPopups();

  // Stop background threads FIRST so they don't touch torn-down resources.
  SnippetProcessor::get().stop();
  Kotoba::KotobaBattle::get().shutdown();
#ifdef KAIWA_HAS_PADDLEOCR
  Kaiwa::OCR::OCRManager::get().stop();
#endif

  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(overlayWindow);
  glfwTerminate();
  Gdiplus::GdiplusShutdown(gdiplusToken);
  Shell_NotifyIcon(NIM_DELETE, &nid);
  LOG_DEBUG("Exiting...\n");
  return 0;
}