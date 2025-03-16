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

// https://paddleocr.bj.bcebos.com/PP-OCRv3/multilingual/Multilingual_PP-OCRv3_det_infer.tar

namespace
{
  using json = nlohmann::json;

  void OCRpoller()
  {
    while (running)
    {
      for (auto &[id, ocr] : ocrids)
      {
        LOG_DEBUG("ID {}\n", id);
      }
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    LOG_DEBUG("Poller stopped\n");
  }

  void SignalHandler(int signum)
  {
    LOG_DEBUG("Signal received: {}\n", signum);
    running = false;
    glfwSetWindowShouldClose(screenOverlay, GLFW_TRUE);
  }

  void hotkeyListener()
  {
    if (!RegisterHotKey(NULL, HOTKEY_CAPTURE_SCREEN, MOD_CONTROL | MOD_ALT, 'X'))
    {
      LOG_DEBUG("Failed to register hotkey!\n");
      return;
    }

    if (!RegisterHotKey(NULL, HOTKEY_GET_TEXT, MOD_SHIFT, 'C'))
    {
      LOG_DEBUG("Failed to register hotkey!\n");
      return;
    }


    MSG msg;
    DWORD timeout = 1000;
    for (; running;)
    {
      if (MsgWaitForMultipleObjects(0, NULL, FALSE, timeout, QS_ALLINPUT) == WAIT_OBJECT_0)
      {
        while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
        {
          if (msg.message == WM_HOTKEY && msg.wParam == HOTKEY_CAPTURE_SCREEN)
          {
            LOG_DEBUG("Ctrl + Alt + X pressed!\n");
            RestoreFromTray(glfwGetWin32Window(screenOverlay));
          }

          if (msg.message == WM_HOTKEY && msg.wParam == HOTKEY_GET_TEXT)
          {
            LOG_DEBUG("Shift + C pressed!\n");
          }

          DispatchMessage(&msg);
        }
      }
    }

    LOG_DEBUG("Hotkey listener stopped\n");
    UnregisterHotKey(NULL, HOTKEY_CAPTURE_SCREEN);
    UnregisterHotKey(NULL, HOTKEY_GET_TEXT);
  }
}

static void glfw_error_callback(int error, const char *description)
{
  LOG_DEBUG("Glfw Error {}: {}\n", error, description);
}

// int WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
int main()
{
  Log::get().configure(TraceType::console);
  Log::get().set_level(TraceSeverity::debug);
  HWND mainHhiddenWindow = CreateHiddenWindow();
  if (mainHhiddenWindow == NULL)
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

  std::thread hotkeyThread(hotkeyListener);
  hotkeyThread.detach();

  ULONG_PTR gdiplusToken;
  Gdiplus::GdiplusStartupInput gdiplusStartupInput;
  Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);
  glfwSetErrorCallback(glfw_error_callback);
  if (!glfwInit())
    return 1;

  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

  screenOverlay = captureOverlayInit();
  textOverlay = captureTextOverlayInit();

  HICON hIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(AppIcon));
  SendMessage(glfwGetWin32Window(screenOverlay), WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
  SendMessage(glfwGetWin32Window(textOverlay), WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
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
  ImGui_ImplGlfw_InitForOpenGL(screenOverlay, true);

  ImGui_ImplOpenGL3_Init("#version 330");

  std::thread poller(OCRpoller);
  poller.detach();
  std::signal(SIGTERM, SignalHandler);
  std::signal(SIGINT, SignalHandler);
  MinimizeToTray(glfwGetWin32Window(screenOverlay));

  while (!glfwWindowShouldClose(screenOverlay))
  {
    glfwPollEvents();
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    // ############################

    if (selection_started)
    {
      auto *draw_list = ImGui::GetForegroundDrawList();
      draw_list->AddRect(ImVec2(initial_x, initial_y), ImVec2(current_x, current_y), IM_COL32(0, 255, 0, 255), 0.0f, 0, 2.0f);
    }

    std::string snippet = KaiwaSnippetProcessor::get().getProcessedSnippet();
    if (!snippet.empty())
    {
      LOG_DEBUG("Snippet: {}\n", snippet);
      popupWindow = createPopUp();
    }

    // ############################

    ImGui::Render();
    int display_w, display_h;
    glfwGetFramebufferSize(screenOverlay, &display_w, &display_h);
    glViewport(0, 0, display_w, display_h);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(screenOverlay);
  }
  LOG_DEBUG("Cleaning up...\n");
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(screenOverlay);
  glfwTerminate();
  Gdiplus::GdiplusShutdown(gdiplusToken);
  KaiwaSnippetProcessor::get().stop();
  LOG_DEBUG("Exiting...\n");
  return 0;
}