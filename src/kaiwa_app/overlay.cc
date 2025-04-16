#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_snippet.hpp"

void systemHotkeyListener()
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
    for (; isAppRunning;)
    {
        if (MsgWaitForMultipleObjects(0, NULL, FALSE, timeout, QS_ALLINPUT) == WAIT_OBJECT_0)
        {
            while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
            {
                if (msg.message == WM_HOTKEY && msg.wParam == HOTKEY_CAPTURE_SCREEN)
                {
                    LOG_DEBUG("Ctrl + Alt + X pressed!\n");
                    kaiwaCurrentMode = KaiwaMode::OCR;
                }

                if (msg.message == WM_HOTKEY && msg.wParam == HOTKEY_GET_TEXT)
                {
                    LOG_DEBUG("Shift + C pressed!\n");
                    kaiwaCurrentMode = KaiwaMode::Lookup;
                }

                DispatchMessage(&msg);
            }
        }
    }

    LOG_DEBUG("Hotkey listener stopped\n");
    UnregisterHotKey(NULL, HOTKEY_CAPTURE_SCREEN);
    UnregisterHotKey(NULL, HOTKEY_GET_TEXT);
}

void drawOCR_UI()
{
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        LOG_DEBUG("Overlay window is not visible\n");
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
        glfwRestoreWindow(overlayWindow);
    }

    GLFWmonitor *monitor = glfwGetPrimaryMonitor();
    const GLFWvidmode *mode = glfwGetVideoMode(monitor);
  
    glViewport(0, 0, mode->width, mode->height);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    glfwSetWindowPos(overlayWindow, 0, 0);
    glfwSetWindowSize(overlayWindow, mode->width-100, mode->height-100);
    glfwSetWindowOpacity(overlayWindow, 0.3f);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    if (selection_started)
    {
        auto *draw_list = ImGui::GetForegroundDrawList();
        draw_list->AddRect(ImVec2(initial_x, initial_y), ImVec2(current_x, current_y), IM_COL32(0, 255, 0, 255), 0.0f, 0, 2.0f);
    }

    ImGui::Render();

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void drawKaiwa_UI()
{
    std::string snippet = KaiwaSnippetProcessor::get().getNextSnippet();
    if (snippet.empty())
    {
        return;
    }

    static std::string lastSnippet = snippet;
    static double lastWindowX = 0;
    static double lastWindowY = 0;

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
        glfwRestoreWindow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }

    if ((lastWindowX == 0 && lastWindowY == 0) || lastSnippet != snippet)
    {
        double x = 0, y = 0;
        getGlobalMousePosX(overlayWindow, &x, &y);
        glfwSetWindowPos(overlayWindow, x, y);
        lastWindowX = x;
        lastWindowY = y;
    }

    glfwSetWindowSize(overlayWindow, 400, 200);
    glfwSetWindowOpacity(overlayWindow, 0.8f);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    int display_w, display_h;
    glfwGetFramebufferSize(overlayWindow, &display_w, &display_h);
    glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(display_w, display_h), ImGuiCond_Always);

    ImGui::Begin("KaiwaLens", nullptr,                 
                     ImGuiWindowFlags_NoNavFocus |
                     ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoTitleBar);

    ImGui::Text(snippet.c_str());

    ImGui::End();
    ImGui::Render();

    glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    lastSnippet = snippet;
}