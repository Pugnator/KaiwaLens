#include "backends/imgui_impl_glfw.h"
#include "misc/cpp/imgui_stdlib.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cfloat>
#include <unordered_set>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_snippet.hpp"

void drawKaiwa_wordInfoWindow()
{
    auto &snippetProcessor = SnippetProcessor::get();
    std::string snippet = snippetProcessor.getNextWordSnippet();
    bool isLoading = snippetProcessor.isLoading();
    if (snippet.empty() && !isLoading)
    {
        return;
    }

    static std::string lastSnippet = snippet;
    static double lastWindowX = 0;
    static double lastWindowY = 0;

    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_TRUE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_FALSE);

    // The word info window must always accept mouse input so users can
    // interact with the dictionary search. Previous code only cleared the
    // pass-through attribute when transitioning from a hidden state, which
    // left the window click-through whenever it was already visible (e.g.,
    // coming from the OCR overlay where pass-through is enabled).
    if (glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH) == GLFW_TRUE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    }

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwRestoreWindow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }

    // Ensure the word info overlay stays above OCR popup windows
    {
        HWND hwnd = glfwGetWin32Window(overlayWindow);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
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
    glfwSetWindowOpacity(overlayWindow, 1.0f);

    // Skip frame if framebuffer is in a transient invalid state
    {
        int fbW = 0, fbH = 0, wW = 0, wH = 0;
        glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
        glfwGetWindowSize(overlayWindow, &wW, &wH);
        if (fbW <= 0 || fbH <= 0 || wW <= 0 || wH <= 0)
        {
            return;
        }
    }

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
    ImGui::SetNextWindowSize(ImVec2(600, 400), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kInnerFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    ImGui::Begin("KaiwaLens", nullptr, kInnerFlags);

    // 食べる
    // What to display:
    // 1. The word info (kanji, reading, meaning)
    // 2. The snippet (the text that was selected)
    const auto infoPtr = snippetProcessor.snapshot(); // shared_ptr copy, no deep copy
    const SnippetInfo &info = *infoPtr;
    const bool hasWordInfo = info.ok && !info.getWords().empty();

    auto computeSingleLineWidth = [](const std::string &text)
    {
        const ImGuiStyle &style = ImGui::GetStyle();
        ImVec2 textSize = ImGui::CalcTextSize(text.c_str(), text.c_str() + text.size());
        float width = textSize.x + style.FramePadding.x * 2.0f;
        float avail = ImGui::GetContentRegionAvail().x;
        if (avail > 0.0f)
        {
            width = (std::min)(width, avail);
        }
        float minWidth = ImGui::GetFrameHeight() + style.FramePadding.x * 2.0f;
        width = (std::max)(width, minWidth);
        return width;
    };

    auto computeMultilineSize = [](const std::string &text)
    {
        const ImGuiStyle &style = ImGui::GetStyle();
        ImVec2 textSize = ImGui::CalcTextSize(text.c_str(), text.c_str() + text.size(), false, -1.0f);
        float avail = ImGui::GetContentRegionAvail().x;
        float width = textSize.x + style.FramePadding.x * 2.0f;
        if (avail > 0.0f)
        {
            width = (std::min)(width, avail);
        }
        float minWidth = ImGui::GetFrameHeight() * 3.0f;
        width = (std::max)(width, minWidth);
        float height = textSize.y + style.FramePadding.y * 2.0f;
        float minHeight = ImGui::GetTextLineHeightWithSpacing() * 2.0f;
        height = (std::max)(height, minHeight);
        return ImVec2(width, height);
    };

    // ── Compact Yomitan-style card ─────────────────────────────────────────
    // The payload (reading + meanings) shows immediately and without tab
    // clicks; kanji breakdown and example sentences are collapsed sections
    // (examples arrive in a background pass — see SnippetProcessor).
    {
        // Header: the looked-up word, large, with its readings beside it.
        ImGui::SetWindowFontScale(1.6f);
        ImGui::TextUnformatted(snippet.c_str());
        ImGui::SetWindowFontScale(1.0f);

        if (isLoading)
        {
            ImGui::TextDisabled("Looking up...");
        }
        else if (!hasWordInfo)
        {
            ImGui::TextDisabled("No dictionary entry found.");
        }
        else
        {
            // Readings, joined, dimmed — copyable via the meanings below.
            std::string readingsLine;
            std::unordered_set<std::string> seenReadings;
            for (const auto &wordInfo : info.getWords())
            {
                for (const auto &reading : wordInfo.getReadings())
                {
                    if (!seenReadings.insert(reading).second)
                    {
                        continue;
                    }
                    if (!readingsLine.empty())
                    {
                        readingsLine += "  ";
                    }
                    readingsLine += reading;
                }
            }
            if (!readingsLine.empty())
            {
                ImGui::TextDisabled("%s", readingsLine.c_str());
            }
            ImGui::Separator();

            // Meanings — the reason the card exists; no tab in the way.
            bool hasMeaning = false;
            std::unordered_set<std::string> seenMeanings;
            size_t meaningIndex = 0;
            for (const auto &wordInfo : info.getWords())
            {
                for (const auto &meaning : wordInfo.getMeanings())
                {
                    if (!seenMeanings.insert(meaning).second)
                    {
                        continue;
                    }
                    hasMeaning = true;
                    ImGui::PushID(static_cast<int>(meaningIndex++));
                    ImVec2 size = computeMultilineSize(meaning);
                    ImGui::InputTextMultiline("##Meaning", const_cast<char *>(meaning.c_str()), meaning.size() + 1,
                                              size,
                                              ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
                    ImGui::PopID();
                }
            }
            if (!hasMeaning)
            {
                ImGui::TextDisabled("No meaning entries available.");
            }
        }
    }

    ImGui::Spacing();

    if (hasWordInfo && ImGui::CollapsingHeader("Kanji"))
    {
        {
            {
                bool hasKanji = false;
                std::unordered_set<std::string> seenKanji;
                size_t kanjiIndex = 0;
                for (const auto &wordInfo : info.getWords())
                {
                    for (const auto &kanji : wordInfo.getKanji())
                    {
                        if (!seenKanji.insert(kanji).second)
                        {
                            continue;
                        }
                        hasKanji = true;
                        ImGui::PushID(static_cast<int>(kanjiIndex++));
                        ImGui::SetWindowFontScale(2.0f);
                        float inputWidth = computeSingleLineWidth(kanji);
                        ImGui::SetNextItemWidth(inputWidth);
                        ImGui::InputText("##Kanji", const_cast<char *>(kanji.c_str()), kanji.size() + 1,
                                         ImGuiInputTextFlags_ReadOnly);
                        ImGui::SetWindowFontScale(1.0f);
                        ImGui::PopID();
                    }
                }

                if (!hasKanji)
                {
                    ImGui::TextUnformatted("No kanji entries available.");
                }
            }
        }
    }

    if (hasWordInfo && ImGui::CollapsingHeader("Examples"))
    {
        {
            {
                bool hasExamples = false;
                bool needsSeparator = false;
                for (const auto &wordInfo : info.getWords())
                {
                    const auto &examples = wordInfo.getExamples();
                    if (examples.empty())
                    {
                        continue;
                    }

                    hasExamples = true;
                    if (info.getWords().size() > 1)
                    {
                        if (needsSeparator)
                        {
                            ImGui::Separator();
                        }
                        ImGui::Text("Entry %u", wordInfo.getId());
                        needsSeparator = true;
                    }

                    ImGui::PushID(static_cast<int>(wordInfo.getId()));
                    size_t exampleIndex = 0;
                    for (const auto &example : examples)
                    {
                        ImGui::PushID(static_cast<int>(exampleIndex++));
                        ImVec2 size = computeMultilineSize(example);
                        ImGui::InputTextMultiline("##Example", const_cast<char *>(example.c_str()), example.size() + 1,
                                                  ImVec2(size.x, ImGui::GetTextLineHeightWithSpacing() * 4.0f),
                                                  ImGuiInputTextFlags_ReadOnly |
                                                      ImGuiInputTextFlags_NoHorizontalScroll);
                        ImGui::Spacing();
                        ImGui::PopID();
                    }
                    ImGui::PopID();
                }

                if (!hasExamples)
                {
                    // The examples pass runs in the background after the fast card.
                    ImGui::TextDisabled("No examples yet — they load a moment after the card.");
                }
            }
        }
    }

    ImGui::End();
    ImGui::Render();

    glClearColor(0.78f, 0.78f, 0.78f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    lastSnippet = snippet;
}