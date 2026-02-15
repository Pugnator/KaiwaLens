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

// Cached OCR result for persistent overlay rendering
#ifdef KAIWA_HAS_PADDLEOCR
static Kaiwa::OCR::OCREngineResult cachedOcrResult;
static Kaiwa::OCR::OCRManager::CaptureRegion cachedOcrRegion{};
static bool hasCachedOcrResult = false;
#endif

void drawOCR_Results()
{
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwRestoreWindow(overlayWindow);
    }

    GLFWmonitor *monitor = glfwGetPrimaryMonitor();
    const GLFWvidmode *mode = glfwGetVideoMode(monitor);

    glViewport(0, 0, mode->width, mode->height);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    glfwSetWindowPos(overlayWindow, 0, 0);
    glfwSetWindowSize(overlayWindow, mode->width - 1, mode->height - 1);
    glfwSetWindowOpacity(overlayWindow, getResultOpacity());

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

#ifdef KAIWA_HAS_PADDLEOCR
    auto& ocrMgr = Kaiwa::OCR::OCRManager::get();
    // Cache new result when available; keep drawing the cached one otherwise
    if (ocrMgr.hasResult()) {
        cachedOcrRegion = ocrMgr.lastCaptureRegion();
        cachedOcrResult = ocrMgr.popResult();
        hasCachedOcrResult = true;

        LOG_INFO("[OCR] Region origin: ({:.0f}, {:.0f})  size: {:.0f}x{:.0f}\n",
                 cachedOcrRegion.x, cachedOcrRegion.y,
                 cachedOcrRegion.w, cachedOcrRegion.h);
        for (size_t k = 0; k < cachedOcrResult.items.size(); ++k) {
            const auto& it = cachedOcrResult.items[k];
            if (it.polygon.size() >= 4) {
                LOG_INFO("[OCR] Box[{}] screen: ({:.0f},{:.0f}) ({:.0f},{:.0f}) ({:.0f},{:.0f}) ({:.0f},{:.0f})  text: {}\n",
                         k,
                         cachedOcrRegion.x + it.polygon[0].x, cachedOcrRegion.y + it.polygon[0].y,
                         cachedOcrRegion.x + it.polygon[1].x, cachedOcrRegion.y + it.polygon[1].y,
                         cachedOcrRegion.x + it.polygon[2].x, cachedOcrRegion.y + it.polygon[2].y,
                         cachedOcrRegion.x + it.polygon[3].x, cachedOcrRegion.y + it.polygon[3].y,
                         it.text);
            }
        }
    }

    if (hasCachedOcrResult) {
        auto* draw_list = ImGui::GetForegroundDrawList();

        for (size_t i = 0; i < cachedOcrResult.items.size(); ++i) {
            const auto &item = cachedOcrResult.items[i];
            if (item.confidence < 0.5)
                continue;
            if (item.polygon.size() < 4)
                continue;

            // Map polygon to screen coordinates
            ImVec2 pts[4];
            for (int j = 0; j < 4; ++j) {
                pts[j].x = static_cast<float>(cachedOcrRegion.x) + item.polygon[j].x;
                pts[j].y = static_cast<float>(cachedOcrRegion.y) + item.polygon[j].y;
            }

            // Draw bounding box outline
            const ImU32 boxColor = IM_COL32(0, 255, 100, 220);
            draw_list->AddQuad(pts[0], pts[1], pts[2], pts[3], boxColor, 2.0f);

            // Compute box dimensions from polygon
            float left   = pts[0].x;
            float top    = pts[0].y;
            float right  = pts[2].x;
            float bottom = pts[2].y;
            float boxW   = right - left;
            float boxH   = bottom - top;
            if (boxW <= 0 || boxH <= 0)
                continue;

            // Compute font scale to fit text inside the box
            ImVec2 naturalSize = ImGui::CalcTextSize(item.text.c_str());
            float scaleX = (naturalSize.x > 0) ? (boxW - 4.0f) / naturalSize.x : 1.0f;
            float scaleY = (naturalSize.y > 0) ? (boxH - 2.0f) / naturalSize.y : 1.0f;
            float fontScale = (std::min)(scaleX, scaleY);
            if (fontScale < 0.3f) fontScale = 0.3f;
            if (fontScale > 4.0f) fontScale = 4.0f;

            // Window inside the bounding box with scaled selectable text
            std::string winId = "##ocr_label_" + std::to_string(i);
            ImGui::SetNextWindowPos(ImVec2(left, top), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(boxW, boxH), ImGuiCond_Always);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.55f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(2.0f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
            ImGui::Begin(winId.c_str(), nullptr,
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoScrollbar);

            ImGui::SetWindowFontScale(fontScale);

            // Read-only input so the user can select & copy
            std::string inputId = "##ocr_txt_" + std::to_string(i);
            float scaledTextW = naturalSize.x * fontScale + 4.0f;
            ImGui::PushItemWidth(scaledTextW);
            ImGui::InputText(inputId.c_str(),
                             const_cast<char*>(item.text.c_str()),
                             item.text.size() + 1,
                             ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_AutoSelectAll);
            ImGui::PopItemWidth();

            if (ImGui::IsItemClicked()) {
                LOG_DEBUG("Clicked on: {}\n", item.text);
                SnippetProcessor::get().addSnippet(item.text);
            }

            ImGui::SetWindowFontScale(1.0f);
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(3);
        }
    }
#else
    OCRProcessor &ocrProcessor = OCRProcessor::get();
    OCRResult result = ocrProcessor.getResult();
    if (!result.id.empty())
    {
        auto* draw_list = ImGui::GetForegroundDrawList();
        for (size_t i = 0; i < result.results.size(); ++i)
        {
            const auto &item = result.results[i];
            if (item.confidence < 0.5)
                continue;
            if (item.box.size() < 4)
                continue;

            // Map polygon to screen coordinates
            ImVec2 pts[4];
            for (int j = 0; j < 4; ++j) {
                pts[j].x = static_cast<float>(result.request.initial_x) + item.box[j].x;
                pts[j].y = static_cast<float>(result.request.initial_y) + item.box[j].y;
            }

            // Draw bounding box outline
            const ImU32 boxColor = IM_COL32(0, 255, 100, 220);
            draw_list->AddQuad(pts[0], pts[1], pts[2], pts[3], boxColor, 2.0f);

            // Compute box dimensions from polygon
            float left   = pts[0].x;
            float top    = pts[0].y;
            float right  = pts[2].x;
            float bottom = pts[2].y;
            float boxW   = right - left;
            float boxH   = bottom - top;
            if (boxW <= 0 || boxH <= 0)
                continue;

            // Compute font scale to fit text inside the box
            ImVec2 naturalSize = ImGui::CalcTextSize(item.text.c_str());
            float scaleX = (naturalSize.x > 0) ? (boxW - 4.0f) / naturalSize.x : 1.0f;
            float scaleY = (naturalSize.y > 0) ? (boxH - 2.0f) / naturalSize.y : 1.0f;
            float fontScale = (std::min)(scaleX, scaleY);
            if (fontScale < 0.3f) fontScale = 0.3f;
            if (fontScale > 4.0f) fontScale = 4.0f;

            // Window inside the bounding box with scaled selectable text
            std::string winId = "##ocr_label_l_" + std::to_string(i);
            ImGui::SetNextWindowPos(ImVec2(left, top), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(boxW, boxH), ImGuiCond_Always);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.55f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(2.0f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
            ImGui::Begin(winId.c_str(), nullptr,
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoScrollbar);

            ImGui::SetWindowFontScale(fontScale);

            std::string inputId = "##ocr_txt_l_" + std::to_string(i);
            float scaledTextW = naturalSize.x * fontScale + 4.0f;
            ImGui::PushItemWidth(scaledTextW);
            ImGui::InputText(inputId.c_str(),
                             const_cast<char*>(item.text.c_str()),
                             item.text.size() + 1,
                             ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_AutoSelectAll);
            ImGui::PopItemWidth();

            if (ImGui::IsItemClicked()) {
                LOG_DEBUG("Clicked on: {}\n", item.text);
                SnippetProcessor::get().addSnippet(item.text);
            }

            ImGui::SetWindowFontScale(1.0f);
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(3);
        }
    }
#endif

    ImGui::Render();

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
