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

#include <algorithm>

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#endif

#include "settings/manager.hpp"

// ── UTF-8 helpers for vertical text ─────────────────────────────────

// Count UTF-8 codepoints in a null-terminated string
static int utf8CharCount(const char* s) {
    int count = 0;
    while (*s) {
        unsigned char c = static_cast<unsigned char>(*s);
        if      (c < 0x80)  s += 1;
        else if (c < 0xE0)  s += 2;
        else if (c < 0xF0)  s += 3;
        else                 s += 4;
        ++count;
    }
    return count;
}

// Insert '\n' between each UTF-8 codepoint so ImGui renders one char per line
static std::string verticalizeText(const std::string& text) {
    std::string result;
    result.reserve(text.size() * 2);
    bool first = true;
    const unsigned char* s = reinterpret_cast<const unsigned char*>(text.c_str());
    while (*s) {
        if (!first) result += '\n';
        first = false;
        int len = 1;
        if      (*s >= 0xF0) len = 4;
        else if (*s >= 0xE0) len = 3;
        else if (*s >= 0xC0) len = 2;
        result.append(reinterpret_cast<const char*>(s), len);
        s += len;
    }
    return result;
}

// Overlay opacity defaults – overridable via settings
static constexpr float kDefaultSelectionOpacity = 0.3f;
static constexpr float kDefaultResultOpacity    = 0.1f;

static float getSelectionOpacity() {
    return Settings::SettingsManager::get().getFloat("ocr.selection_opacity", kDefaultSelectionOpacity);
}
static float getResultOpacity() {
    return Settings::SettingsManager::get().getFloat("ocr.result_opacity", kDefaultResultOpacity);
}

void drawOCR_UI()
{
    // Always disable passthrough so mouse events reach the overlay,
    // regardless of whether the window was already visible.
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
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
        ImFont* font = ImGui::GetFont();
        // LegacySize is the raw pixel size passed to AddFont (before Scale)
        const float refSize = font->LegacySize;
        // PushFont applies the font's Scale on top, so divide it out
        const float fontScale = ImGui::GetFontSize() / refSize;

        for (size_t i = 0; i < cachedOcrResult.items.size(); ++i) {
            const auto &item = cachedOcrResult.items[i];
            if (item.confidence < 0.3f)
                continue;
            if (item.polygon.size() < 4)
                continue;

            // Map polygon to screen coordinates
            ImVec2 pts[4];
            for (int j = 0; j < 4; ++j) {
                pts[j].x = static_cast<float>(cachedOcrRegion.x) + item.polygon[j].x;
                pts[j].y = static_cast<float>(cachedOcrRegion.y) + item.polygon[j].y;
            }

            // Compute axis-aligned bounding box from all 4 polygon points
            float left   = (std::min)({pts[0].x, pts[1].x, pts[2].x, pts[3].x});
            float top    = (std::min)({pts[0].y, pts[1].y, pts[2].y, pts[3].y});
            float right  = (std::max)({pts[0].x, pts[1].x, pts[2].x, pts[3].x});
            float bottom = (std::max)({pts[0].y, pts[1].y, pts[2].y, pts[3].y});

            constexpr float kBoxPad = 4.0f;
            left   -= kBoxPad;
            top    -= kBoxPad;
            right  += kBoxPad;
            bottom += kBoxPad;

            float boxW   = right - left;
            float boxH   = bottom - top;
            if (boxW <= 0 || boxH <= 0)
                continue;

            // Draw bounding box outline
            const ImU32 boxColor = IM_COL32(0, 255, 100, 220);
            draw_list->AddRect(ImVec2(left, top), ImVec2(right, bottom), boxColor, 0.0f, 0, 2.0f);

            // ── Detect vertical text from aspect ratio ──────────────
            const int numChars = utf8CharCount(item.text.c_str());
            const bool isVertical = (boxH > boxW * 1.5f) && (numChars >= 2);

            if (isVertical) {
                // Vertical: scale so one char fills box width, all chars stack in box height
                constexpr float kPad = 6.0f;
                float scaleByW = (boxW - kPad) / refSize;
                float scaleByH = (boxH - kPad) / (numChars * refSize);
                float fitScale  = (std::min)(scaleByW, scaleByH);
                float targetBaseSize = refSize * fitScale / fontScale;
                if (targetBaseSize < 2.0f) targetBaseSize = 2.0f;

                float renderedChar = refSize * fitScale;
                float totalH = numChars * renderedChar;
                float padX = (boxW - renderedChar) * 0.5f;
                float padY = (boxH - totalH) * 0.5f;
                if (padX < 1.0f) padX = 1.0f;
                if (padY < 1.0f) padY = 1.0f;

                std::string vertText = verticalizeText(item.text);

                std::string winId = "##ocr_label_" + std::to_string(i);
                ImGui::SetNextWindowPos(ImVec2(left, top), ImGuiCond_Always);
                ImGui::SetNextWindowSize(ImVec2(boxW, boxH), ImGuiCond_Always);
                ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0.55f));
                ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
                ImGui::Begin(winId.c_str(), nullptr,
                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                    ImGuiWindowFlags_NoScrollbar);

                ImGui::PushFont(nullptr, targetBaseSize);

                std::string inputId = "##ocr_vtxt_" + std::to_string(i);
                ImGui::InputTextMultiline(inputId.c_str(),
                    vertText.data(), vertText.size() + 1,
                    ImVec2(boxW - padX * 2, boxH - padY * 2),
                    ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);

                bool clicked = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
                            && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                ImGui::PopFont();
                ImGui::End();
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(3);
                if (clicked) {
                    LOG_DEBUG("Clicked vertical: {}\n", item.text);
                    SnippetProcessor::get().addSnippet(item.text);
                }
            } else {
            // ── Horizontal (existing logic) ─────────────────────────
            constexpr float kPad = 6.0f;
            ImVec2 refMeasure = font->CalcTextSizeA(refSize, FLT_MAX, -1.0f,
                                                    item.text.c_str());
            float scaleX = (refMeasure.x > 0) ? (boxW - kPad) / refMeasure.x : 1.0f;
            float scaleY = (refMeasure.y > 0) ? (boxH - kPad) / refMeasure.y : 1.0f;
            float fitScale = (std::min)(scaleX, scaleY);
            // PushFont renders at targetBaseSize * fontScale, so compensate
            float targetBaseSize = refSize * fitScale / fontScale;
            if (targetBaseSize < 2.0f)  targetBaseSize = 2.0f;

            // Predict rendered text size for centering (at actual pixel size)
            ImVec2 renderedSize = font->CalcTextSizeA(
                refSize * fitScale, FLT_MAX, -1.0f, item.text.c_str());
            float padX = (boxW - renderedSize.x) * 0.5f;
            float padY = (boxH - renderedSize.y) * 0.5f;
            if (padX < 1.0f) padX = 1.0f;
            if (padY < 1.0f) padY = 1.0f;

            // Window inside the bounding box with selectable text
            std::string winId = "##ocr_label_" + std::to_string(i);
            ImGui::SetNextWindowPos(ImVec2(left, top), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(boxW, boxH), ImGuiCond_Always);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.55f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
            ImGui::Begin(winId.c_str(), nullptr,
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoScrollbar);

            // PushFont(NULL, baseSize) sets unscaled size; global factors apply on top
            ImGui::PushFont(nullptr, targetBaseSize);

            std::string inputId = "##ocr_txt_" + std::to_string(i);
            ImGui::PushItemWidth(boxW);
            ImGui::InputText(inputId.c_str(),
                             const_cast<char*>(item.text.c_str()),
                             item.text.size() + 1,
                             ImGuiInputTextFlags_ReadOnly);
            ImGui::PopItemWidth();

            bool clicked = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
                        && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            ImGui::PopFont();
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(3);
            if (clicked) {
                LOG_DEBUG("Clicked on: {}\n", item.text);
                SnippetProcessor::get().addSnippet(item.text);
            }
            } // else horizontal
        }
    }
#else
    OCRProcessor &ocrProcessor = OCRProcessor::get();
    OCRResult result = ocrProcessor.getResult();
    if (!result.id.empty())
    {
        auto* draw_list = ImGui::GetForegroundDrawList();
        ImFont* font = ImGui::GetFont();
        const float refSize = font->LegacySize;
        const float fontScale = ImGui::GetFontSize() / refSize;

        for (size_t i = 0; i < result.results.size(); ++i)
        {
            const auto &item = result.results[i];
            if (item.confidence < 0.3f)
                continue;
            if (item.box.size() < 4)
                continue;

            // Map polygon to screen coordinates
            ImVec2 pts[4];
            for (int j = 0; j < 4; ++j) {
                pts[j].x = static_cast<float>(result.request.initial_x) + item.box[j].x;
                pts[j].y = static_cast<float>(result.request.initial_y) + item.box[j].y;
            }

            // Compute axis-aligned bounding box from all 4 polygon points
            float left   = (std::min)({pts[0].x, pts[1].x, pts[2].x, pts[3].x});
            float top    = (std::min)({pts[0].y, pts[1].y, pts[2].y, pts[3].y});
            float right  = (std::max)({pts[0].x, pts[1].x, pts[2].x, pts[3].x});
            float bottom = (std::max)({pts[0].y, pts[1].y, pts[2].y, pts[3].y});

            constexpr float kBoxPad = 4.0f;
            left   -= kBoxPad;
            top    -= kBoxPad;
            right  += kBoxPad;
            bottom += kBoxPad;

            float boxW   = right - left;
            float boxH   = bottom - top;
            if (boxW <= 0 || boxH <= 0)
                continue;

            // Draw bounding box outline
            const ImU32 boxColor = IM_COL32(0, 255, 100, 220);
            draw_list->AddRect(ImVec2(left, top), ImVec2(right, bottom), boxColor, 0.0f, 0, 2.0f);

            // ── Detect vertical text from aspect ratio ──────────────
            const int numChars = utf8CharCount(item.text.c_str());
            const bool isVertical = (boxH > boxW * 1.5f) && (numChars >= 2);

            if (isVertical) {
                constexpr float kPad = 6.0f;
                float scaleByW = (boxW - kPad) / refSize;
                float scaleByH = (boxH - kPad) / (numChars * refSize);
                float fitScale  = (std::min)(scaleByW, scaleByH);
                float targetBaseSize = refSize * fitScale / fontScale;
                if (targetBaseSize < 2.0f) targetBaseSize = 2.0f;

                float renderedChar = refSize * fitScale;
                float totalH = numChars * renderedChar;
                float padX = (boxW - renderedChar) * 0.5f;
                float padY = (boxH - totalH) * 0.5f;
                if (padX < 1.0f) padX = 1.0f;
                if (padY < 1.0f) padY = 1.0f;

                std::string vertText = verticalizeText(item.text);

                std::string winId = "##ocr_label_l_" + std::to_string(i);
                ImGui::SetNextWindowPos(ImVec2(left, top), ImGuiCond_Always);
                ImGui::SetNextWindowSize(ImVec2(boxW, boxH), ImGuiCond_Always);
                ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0.55f));
                ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
                ImGui::Begin(winId.c_str(), nullptr,
                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                    ImGuiWindowFlags_NoScrollbar);

                ImGui::PushFont(nullptr, targetBaseSize);

                std::string inputId = "##ocr_vtxt_l_" + std::to_string(i);
                ImGui::InputTextMultiline(inputId.c_str(),
                    vertText.data(), vertText.size() + 1,
                    ImVec2(boxW - padX * 2, boxH - padY * 2),
                    ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);

                bool clicked = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
                            && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                ImGui::PopFont();
                ImGui::End();
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(3);
                if (clicked) {
                    LOG_DEBUG("Clicked vertical: {}\n", item.text);
                    SnippetProcessor::get().addSnippet(item.text);
                }
            } else {
            // ── Horizontal (existing logic) ─────────────────────────
            constexpr float kPad = 6.0f;
            ImVec2 refMeasure = font->CalcTextSizeA(refSize, FLT_MAX, -1.0f,
                                                    item.text.c_str());
            float scaleX = (refMeasure.x > 0) ? (boxW - kPad) / refMeasure.x : 1.0f;
            float scaleY = (refMeasure.y > 0) ? (boxH - kPad) / refMeasure.y : 1.0f;
            float fitScale = (std::min)(scaleX, scaleY);
            float targetBaseSize = refSize * fitScale / fontScale;
            if (targetBaseSize < 2.0f)  targetBaseSize = 2.0f;

            // Predict rendered text size for centering (at actual pixel size)
            ImVec2 renderedSize = font->CalcTextSizeA(
                refSize * fitScale, FLT_MAX, -1.0f, item.text.c_str());
            float padX = (boxW - renderedSize.x) * 0.5f;
            float padY = (boxH - renderedSize.y) * 0.5f;
            if (padX < 1.0f) padX = 1.0f;
            if (padY < 1.0f) padY = 1.0f;

            // Window inside the bounding box with selectable text
            std::string winId = "##ocr_label_l_" + std::to_string(i);
            ImGui::SetNextWindowPos(ImVec2(left, top), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(boxW, boxH), ImGuiCond_Always);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.55f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
            ImGui::Begin(winId.c_str(), nullptr,
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoScrollbar);

            ImGui::PushFont(nullptr, targetBaseSize);

            std::string inputId = "##ocr_txt_l_" + std::to_string(i);
            ImGui::PushItemWidth(boxW);
            ImGui::InputText(inputId.c_str(),
                             const_cast<char*>(item.text.c_str()),
                             item.text.size() + 1,
                             ImGuiInputTextFlags_ReadOnly);
            ImGui::PopItemWidth();

            bool clicked = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
                        && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            ImGui::PopFont();
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(3);
            if (clicked) {
                LOG_DEBUG("Clicked on: {}\n", item.text);
                SnippetProcessor::get().addSnippet(item.text);
            }
            } // else horizontal
        }
    }
#endif

    ImGui::Render();

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
