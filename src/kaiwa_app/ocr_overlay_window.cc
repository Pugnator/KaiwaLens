#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_ocr.hpp"
#include "kaiwa_snippet.hpp"
#include "logger/log.hpp"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#endif

#include "settings/manager.hpp"

// Overlay opacity defaults – overridable via settings
static constexpr float kDefaultSelectionOpacity = 0.3f;
static constexpr float kDefaultResultOpacity    = 0.7f;

static float getSelectionOpacity() {
    return Settings::SettingsManager::get().getFloat("ocr.selection_opacity", kDefaultSelectionOpacity);
}
static float getResultOpacity() {
    return Settings::SettingsManager::get().getFloat("ocr.result_opacity", kDefaultResultOpacity);
}

void drawOCR_UI()
{
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
        glfwRestoreWindow(overlayWindow);
    }

    GLFWmonitor *monitor = glfwGetPrimaryMonitor();
    const GLFWvidmode *mode = glfwGetVideoMode(monitor);

    glViewport(0, 0, mode->width, mode->height);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    glfwSetWindowPos(overlayWindow, 0, 0);
    glfwSetWindowSize(overlayWindow, mode->width - 1, mode->height - 1);
    glfwSetWindowOpacity(overlayWindow, getSelectionOpacity());

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    if (selection_started)
    {
        auto *draw_list = ImGui::GetForegroundDrawList();
        draw_list->AddRect(ImVec2(initial_x, initial_y), ImVec2(current_x, current_y), IM_COL32(0, 255, 0, 255), 0.0f, 0, 2.0f);
    }

#ifdef KAIWA_HAS_PADDLEOCR
    // Show OCR engine status indicator
    {
        auto& ocrMgr = Kaiwa::OCR::OCRManager::get();
        const char* statusText = nullptr;
        ImU32 statusColor = IM_COL32(200, 200, 200, 180);

        if (ocrMgr.isProcessing()) {
            statusText = "Recognizing...";
            statusColor = IM_COL32(255, 255, 100, 220);
        } else if (!ocrMgr.isReady()) {
            statusText = "OCR unavailable";
            statusColor = IM_COL32(255, 100, 100, 220);
        }

        if (statusText) {
            auto* draw_list = ImGui::GetForegroundDrawList();
            ImVec2 textPos(10.f, 10.f);
            draw_list->AddText(textPos, statusColor, statusText);
        }
    }
#endif

    ImGui::Render();

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void drawOCR_Results()
{
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
        glfwRestoreWindow(overlayWindow);
    }

    GLFWmonitor *monitor = glfwGetPrimaryMonitor();
    const GLFWvidmode *mode = glfwGetVideoMode(monitor);

    glViewport(0, 0, mode->width, mode->height);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    glfwSetWindowPos(overlayWindow, 0, 0);
    glfwSetWindowSize(overlayWindow, mode->width - 1, mode->height - 1);
    glfwSetWindowOpacity(overlayWindow, getResultOpacity());

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

#ifdef KAIWA_HAS_PADDLEOCR
    auto& ocrMgr = Kaiwa::OCR::OCRManager::get();
    if (ocrMgr.hasResult()) {
        auto region = ocrMgr.lastCaptureRegion();
        auto result = ocrMgr.popResult();
        for (const auto &item : result.items) {
            if (item.confidence < 0.5)
                continue;
            if (item.polygon.size() < 4)
                continue;

            float left_top_x = item.polygon[0].x;
            float left_top_y = item.polygon[0].y;
            float right_bottom_x = item.polygon[2].x;
            float right_bottom_y = item.polygon[2].y;

            float width = right_bottom_x - left_top_x;
            float height = right_bottom_y - left_top_y;
            float ox = static_cast<float>(region.x) + left_top_x;
            float oy = static_cast<float>(region.y) + left_top_y;
            ImGui::SetNextWindowPos(ImVec2(ox, oy), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
            ImGui::Begin(item.text.c_str(), nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoDecoration);
            ImGui::SetCursorScreenPos(ImVec2(ox, oy - 7));
            if (ImGui::InvisibleButton(item.text.c_str(), ImVec2(width, height)))
            {
                LOG_DEBUG("Clicked on: {}\n", item.text);
                SnippetProcessor::get().addSnippet(item.text);
            }
            ImGui::SetCursorScreenPos(ImVec2(ox, oy - 7));
            ImGui::Text("%s", item.text.c_str());
            ImGui::End();
        }
    }
#else
    OCRProcessor &ocrProcessor = OCRProcessor::get();
    OCRResult result = ocrProcessor.getResult();
    if (!result.id.empty())
    {
        for (const auto &item : result.results)
        {
            if (item.confidence < 0.5)
            {
                continue;
            }
            float left_top_x = item.box[0].x;
            float left_top_y = item.box[0].y;
            float right_bottom_x = item.box[2].x;
            float right_bottom_y = item.box[2].y;

            float width = right_bottom_x - left_top_x;
            float height = right_bottom_y - left_top_y;
            ImGui::SetNextWindowPos(ImVec2(result.request.initial_x + left_top_x, result.request.initial_y + left_top_y), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
            ImGui::Begin(item.text.c_str(), nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoDecoration);
            ImGui::SetCursorScreenPos(ImVec2(result.request.initial_x + left_top_x, result.request.initial_y + left_top_y - 7));
            if (ImGui::InvisibleButton(item.text.c_str(), ImVec2(width, height)))
            {
                LOG_DEBUG("Clicked on: {}\n", item.text);
                SnippetProcessor::get().addSnippet(item.text);
            }
            ImGui::SetCursorScreenPos(ImVec2(result.request.initial_x + left_top_x, result.request.initial_y + left_top_y - 7));
            ImGui::Text(item.text.c_str());
            ImGui::End();
        }
    }
#endif

    ImGui::Render();

    glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
