#include "backends/imgui_impl_glfw.h"
#include "misc/cpp/imgui_stdlib.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_snippet.hpp"

void drawKaiwa_wordInfoWindow()
{
  std::string snippet = SnippetProcessor::get().getNextWordSnippet();
  if (snippet.empty())
  {
    return;
  }

  static std::string lastSnippet = snippet;
  static double lastWindowX = 0;
  static double lastWindowY = 0;

  if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
  glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);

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

  glfwSetWindowSize(overlayWindow, 600, 399);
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

  // 食べる
  // What to display:
  // 1. The word info (kanji, reading, meaning)
  // 2. The snippet (the text that was selected)
  auto info = SnippetProcessor::get().processInfo();
  if (!info.ok)
  {
    ImGui::Text("No word info available");
    ImGui::End();
    return;
  }

  if (ImGui::BeginTabBar("MainTabs"))
  {
    if (ImGui::BeginTabItem(snippet.c_str()))
    {
      ImGui::SetItemTooltip("Brief info about the word");
      for (const auto &word : info.getWords())
      {
        WordInfo wordInfo(word);
        for (const auto &reading : wordInfo.getReadings())
        {
          ImGui::Text("%s", reading.c_str());
          std::string readingCopy = reading;
          //ImGui::InputText(snippet.c_str(), &readingCopy, ImGuiInputTextFlags_ReadOnly);
        }
      }
      ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("意味"))
    {
      ImGui::SetItemTooltip("Meaning of the word");
      for (const auto &word : info.getWords())
      {
        WordInfo wordInfo(word);
        for (const auto &meaning : wordInfo.getMeanings())
        {
          ImGui::Text(meaning.c_str());
        }
      }

      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("字"))
    {
      ImGui::SetItemTooltip("Kanji of the word");
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("例文"))
    {
      ImGui::SetItemTooltip("Example sentences of the word");
      ImGui::EndTabItem();
    }

    ImGui::EndTabBar();
  }

  ImGui::End();
  ImGui::Render();

  glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
  lastSnippet = snippet;
}