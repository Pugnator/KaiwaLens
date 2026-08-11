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
#include "furigana_layout.hpp"
#include "nihongo/furigana.hpp"

namespace
{
/// Draw one word as ruby over its base text (#289 §3).
///
/// The layout arithmetic lives in furigana_layout.cc and is unit-tested; this
/// is only the ImGui half — measure, reserve the space, and blit two lines.
/// Reserving with Dummy() is what keeps the surrounding layout honest: without
/// it ImGui would not know the run occupies two lines and the next widget
/// would overlap the ruby.
void drawFuriganaSegments(const std::vector<Nihongo::FuriganaSegment> &segments)
{
    if (segments.empty())
    {
        return;
    }

    constexpr float kRubyScale = 0.5f;
    constexpr float kLineGap = 1.0f;

    const float baseHeight = ImGui::GetTextLineHeight();
    const auto measure = [](const std::string &text, float scale) -> float
    { return ImGui::CalcTextSize(text.c_str()).x * scale; };

    const auto layout = KaiwaUI::layoutFurigana(segments, measure, kRubyScale, kLineGap, baseHeight);
    if (layout.segments.empty())
    {
        return;
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *draw = ImGui::GetWindowDrawList();
    ImFont *font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const ImU32 baseColour = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 rubyColour = ImGui::GetColorU32(ImGuiCol_TextDisabled);

    const float rubyY = origin.y;
    const float baseY = origin.y + baseHeight * kRubyScale + kLineGap;

    for (const auto &segment : layout.segments)
    {
        if (!segment.ruby.empty())
        {
            draw->AddText(font, fontSize * kRubyScale, ImVec2(origin.x + segment.rubyX, rubyY), rubyColour,
                          segment.ruby.c_str());
        }
        draw->AddText(font, fontSize, ImVec2(origin.x + segment.baseX, baseY), baseColour, segment.base.c_str());
    }

    ImGui::Dummy(ImVec2(layout.width, layout.height));
}

/// Ruby for the dictionary form: 食べる over たべる.
void drawFuriganaRun(const std::string &surface, const std::string &reading)
{
    drawFuriganaSegments(Nihongo::distributeFurigana(surface, reading));
}

/// Ruby for the form actually on screen (#289 §3). Which alignment applies is
/// decided in core (distributeFuriganaForDisplay) so it can be tested without
/// a window; this only draws the answer.
void drawFuriganaForSurface(const std::string &scanned, const std::string &dictionaryForm, const std::string &reading)
{
    drawFuriganaSegments(Nihongo::distributeFuriganaForDisplay(scanned, dictionaryForm, reading));
}
} // namespace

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
            // Readings. Where the word has a kanji spelling, the reading is
            // drawn as ruby over the characters it belongs to (#289 §3) —
            // 食[た]べる rather than "食べる" and "たべる" side by side, which
            // told the reader the two were related and nothing more.
            //
            // Alignment can decline (irregular readings like 大人/おとな have
            // no per-character correspondence), in which case distributeFurigana
            // returns the whole word with the whole reading and this renders
            // exactly the flat line it always did.
            std::unordered_set<std::string> seenReadings;
            std::string plainReadings;

            for (const auto &wordInfo : info.getWords())
            {
                const auto &kanjiForms = wordInfo.getKanji();
                for (const auto &reading : wordInfo.getReadings())
                {
                    if (!seenReadings.insert(reading).second)
                    {
                        continue;
                    }
                    if (kanjiForms.empty())
                    {
                        // Kana-only word: nothing to annotate.
                        if (!plainReadings.empty())
                        {
                            plainReadings += "  ";
                        }
                        plainReadings += reading;
                        continue;
                    }
                    drawFuriganaForSurface(wordInfo.getSurface(), kanjiForms.front(), reading);
                }
            }

            if (!plainReadings.empty())
            {
                ImGui::TextDisabled("%s", plainReadings.c_str());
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