#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <future>
#include <mutex>
#include <string>

#include "kaiwa_app.hpp"
#include "kaiwalens.hpp"

namespace
{
  struct UpdateState
  {
    std::mutex mutex;
  std::future<bool> worker;
  bool running = false;
  bool windowVisible = false;
  bool shouldFocusWindow = false;
  bool cancelRequested = false;
  bool hasResult = false;
  bool success = false;
  int progress = 0;
  std::string message = "Ready.";
  };

  UpdateState &state()
  {
    static UpdateState global;
    return global;
  }

  void updateProgressFromCallback(int pct, const char *msg)
  {
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.progress = (std::max)(0, (std::min)(pct, 100));
    if (msg != nullptr)
    {
      s.message = msg;
    }
  }

  void markUpdateFinished(bool ok)
  {
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.running = false;
    s.hasResult = true;
    s.success = ok;
    if (ok)
    {
      s.progress = 100;
      s.message = "Dictionaries updated successfully.";
    }
    else
    {
      s.message = "Dictionary update failed.";
    }
  }

  void requestCancel()
  {
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.running)
      return;
    s.cancelRequested = true;
    DictManagement::cancelUpdate();
    s.message = "Cancelling update...";
  }
}

bool startDictionaryUpdate(bool showWindow)
{
  auto &s = state();
  {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (showWindow)
    {
      s.windowVisible = true;
      s.shouldFocusWindow = true;
    }

    if (s.running)
    {
      return false;
    }

    s.running = true;
    s.cancelRequested = false;
    s.hasResult = false;
    s.success = false;
    s.progress = 0;
    s.message = "Preparing dictionary update...";
    if (showWindow)
    {
      s.windowVisible = true;
      s.shouldFocusWindow = true;
    }
  }

  auto worker = std::async(std::launch::async, []() {
    bool ok = DictManagement::updateDatabases([](int pct, const char *msg) {
      updateProgressFromCallback(pct, msg);
    });
    markUpdateFinished(ok);
    return ok;
  });

  {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.worker = std::move(worker);
  }

  return true;
}

bool isDictionaryUpdateRunning()
{
  auto &s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  return s.running;
}

bool isDictionaryUpdateWindowVisible()
{
  auto &s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  return s.windowVisible;
}

void requestDictionaryUpdateCancel()
{
  requestCancel();
}

DictionaryUpdateView getDictionaryUpdateView()
{
  auto &s = state();
  std::lock_guard<std::mutex> lock(s.mutex);
  return DictionaryUpdateView{
      .running = s.running,
      .windowVisible = s.windowVisible,
      .cancelRequested = s.cancelRequested,
      .hasResult = s.hasResult,
      .success = s.success,
      .progress = s.progress,
      .message = s.message};
}

bool drawDictionaryUpdateContent(bool showCloseButton)
{
  DictionaryUpdateView view = getDictionaryUpdateView();

  int clampedProgress = (std::max)(0, (std::min)(view.progress, 100));
  float progressValue = static_cast<float>(clampedProgress) / 100.0f;
  ImVec2 avail = ImGui::GetContentRegionAvail();
  float progressWidth = avail.x > 0.0f ? avail.x : 320.0f;

  ImGui::TextUnformatted(view.running ? "Updating dictionaries" : "Dictionary update status");
  ImGui::Spacing();

  std::string progressLabel = std::to_string(clampedProgress) + "%";
  ImGui::ProgressBar(progressValue, ImVec2(progressWidth, 0.0f), progressLabel.c_str());

  ImGui::Spacing();
  if (!view.message.empty())
  {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + progressWidth);
    ImGui::TextWrapped("%s", view.message.c_str());
    ImGui::PopTextWrapPos();
  }

  if (view.hasResult && !view.running)
  {
    ImGui::Spacing();
    ImVec4 color = view.success ? ImVec4(0.2f, 0.6f, 0.2f, 1.0f) : ImVec4(0.8f, 0.25f, 0.25f, 1.0f);
    ImGui::TextColored(color, view.success ? "Update complete." : "Update failed.");
  }

  bool requestClose = false;
  if (showCloseButton)
  {
    ImGui::Spacing();
    ImGui::BeginDisabled(!view.running);
    if (ImGui::Button(view.cancelRequested ? "Cancelling..." : "Cancel", ImVec2(120.0f, 0.0f)))
    {
      if (!view.cancelRequested)
      {
        requestDictionaryUpdateCancel();
      }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(view.running);
    if (ImGui::Button("Close", ImVec2(120.0f, 0.0f)))
    {
      requestClose = true;
    }
    ImGui::EndDisabled();
  }

  return requestClose;
}

void drawKaiwa_updateWindow()
{
  auto &s = state();
  bool windowVisible = false;
  bool shouldFocus = false;
  {
    std::lock_guard<std::mutex> lock(s.mutex);
    windowVisible = s.windowVisible;
    shouldFocus = s.shouldFocusWindow;
    s.shouldFocusWindow = false;
  }

  if (!windowVisible)
  {
    glfwSetWindowOpacity(overlayWindow, 0.0f);
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    return;
  }

  if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
  glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);

  if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
  {
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    glfwRestoreWindow(overlayWindow);
  }

  glfwSetWindowOpacity(overlayWindow, 0.95f);
  // Resize the GLFW window to snugly fit the ImGui content.
  const ImVec2 desiredSize = ImVec2(520.0f, 200.0f);
  glfwSetWindowSize(overlayWindow, static_cast<int>(desiredSize.x), static_cast<int>(desiredSize.y));
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplGlfw_NewFrame();
  ImGui::NewFrame();
  glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
  ImGui::SetNextWindowSize(ImVec2(desiredSize.x - 30.0f, 0.0f), ImGuiCond_Appearing);
  if (shouldFocus)
  {
    ImGui::SetNextWindowFocus();
  }

  bool windowOpen = true;
  if (ImGui::Begin("Dictionary Update", &windowOpen, ImGuiWindowFlags_NoCollapse))
  {
    bool closeRequested = drawDictionaryUpdateContent(true);
    if (closeRequested && !isDictionaryUpdateRunning())
    {
      windowOpen = false;
    }
  }
  ImGui::End();

  ImGui::Render();
  glClear(GL_COLOR_BUFFER_BIT);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

  if (!windowOpen)
  {
    std::lock_guard<std::mutex> lock(s.mutex);
    s.windowVisible = false;
  }

  if (!isDictionaryUpdateWindowVisible())
  {
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    glfwSetWindowOpacity(overlayWindow, 0.0f);
  }
}
