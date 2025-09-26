#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_snippet.hpp"

void drawKaiwa_dictionaryWindow()
{

  if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
  glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);

  if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
  {
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    glfwRestoreWindow(overlayWindow);
    glfwFocusWindow(overlayWindow);
  }

  glfwSetWindowPos(overlayWindow, 600, 400);
  glfwSetWindowSize(overlayWindow, 600, 400);
  glfwSetWindowOpacity(overlayWindow, 0.8f);
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplGlfw_NewFrame();
  ImGui::NewFrame();
  glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
  ImGui::SetNextWindowSize(ImVec2(600, 400), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

  const ImGuiWindowFlags kInnerFlags =
      ImGuiWindowFlags_NoTitleBar |
      ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoResize |
      ImGuiWindowFlags_NoCollapse;

  ImGui::Begin("KaiwaLens", nullptr,
               kInnerFlags);

  // 2) Make all inner content fill the window
  // Start a child covering all available area; it auto-resizes with the window.
  if (ImGui::BeginChild("FillContent", ImGui::GetContentRegionAvail(), false, ImGuiWindowFlags_None))
  {
    static char queryBuf[256] = {0};

    if (ImGui::BeginTabBar("MainTabs"))
    {
      // Tab 1: Search
      if (ImGui::BeginTabItem("Search"))
      {
        static char queryBuf[256] = {0};
        ImGui::TextUnformatted("Enter query:");

        // Input + button on one line
        ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue;
        ImGuiStyle &style = ImGui::GetStyle();
        ImVec2 avail = ImGui::GetContentRegionAvail();

        // Button natural size
        ImVec2 btn = ImGui::CalcTextSize("Search");
        btn.x += style.FramePadding.x * 2.0f;
        btn.y = ImGui::GetFrameHeight();

        float inputWidth = avail.x - btn.x - style.ItemSpacing.x;
        if (inputWidth < 100.0f)
          inputWidth = 100.0f;

        ImGui::SetNextItemWidth(inputWidth);
        bool submitted = ImGui::InputText("##query", queryBuf, IM_ARRAYSIZE(queryBuf), flags);
        ImGui::SameLine();
        bool clicked = ImGui::Button("Search", btn);

        if (submitted || clicked)
        {
          auto onSearch = [](const char * /*q*/)
          {
            // TODO: implement search action
          };
          onSearch(queryBuf);
        }

        ImGui::EndTabItem();
      }

      // Tab 2: Empty (placeholder)
      if (ImGui::BeginTabItem("Empty"))
      {
        // intentionally empty for now
        ImGui::EndTabItem();
      }

      ImGui::EndTabBar();
    }
  }
  ImGui::EndChild(); // FillContent

  ImGui::End();
  ImGui::Render();

  glClear(GL_COLOR_BUFFER_BIT);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
