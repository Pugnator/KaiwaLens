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
#include "word_card_model.hpp"
#include "kanji_stroke_widget.hpp"
#include "nihongo/grammar/constructions.hpp"
#include "nihongo/grammar/word_analyzer.hpp"
#include "nihongo/unicode_convert.hpp"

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
    int fbW = 0, fbH = 0;
    {
        int wW = 0, wH = 0;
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
    // Pinned to the actual framebuffer, under its own name, never saved.
    // The card used to Begin("KaiwaLens") — the SAME window name every other
    // mode uses — sized with FirstUseEver. The full-screen OCR overlay had
    // persisted Size=2560,1415 into imgui.ini under that shared name, so the
    // card ran as a 1415px-tall ImGui window inside a 399px OS window:
    // content shorter than the phantom height had scrollMaxY == 0, the
    // framebuffer clipped it at 399px, and the wheel arrived with nothing to
    // move. Cards taller than the phantom height scrolled fine, which is
    // what made the bug look intermittent.
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(fbW), static_cast<float>(fbH)), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kInnerFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
                                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                         ImGuiWindowFlags_NoSavedSettings;

    ImGui::Begin("KaiwaLensWordInfo", nullptr, kInnerFlags);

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

    // ── The card, per the #338 mockup ──────────────────────────────────────
    // Header: the scanned word, large, with its grammar traced ON the word —
    // over-bracket on the stem, under-bracket labelling the construction —
    // and the reading of the form actually on screen beside it. Then the
    // dictionary form with its first gloss, then Word | Kanji | Examples
    // tabs. Span arithmetic lives in word_card_model.cc (unit-tested); this
    // function only measures pixels and draws lines.
    {
        // Construction matching is Lua-backed; per-frame would re-enter the
        // interpreter sixty times a second for an answer that only changes
        // with the snippet. Cached on the snippet text, like the strokes (#337).
        static std::string cachedFor;
        static KaiwaUI::WordCardModel cardModel;
        if (cachedFor != snippet || !hasWordInfo)
        {
            std::string dictForm;
            std::string dictReading;
            std::string gloss;
            if (hasWordInfo)
            {
                const auto &top = info.getWords().front();
                dictForm = !top.getKanji().empty() ? top.getKanji().front()
                                                   : (!top.getReadings().empty() ? top.getReadings().front() : "");
                if (!top.getReadings().empty())
                {
                    dictReading = top.getReadings().front();
                }
                if (!top.getMeanings().empty())
                {
                    gloss = top.getMeanings().front();
                }
            }
            static Grammar::ConstructionFinder constructionFinder; // Lua-locked (#329)

            // ません is inflection, not a catalogue construction; its label
            // comes from the analyzer's own vocabulary ("polite negative").
            std::string inflectionLabel;
            if (hasWordInfo && snippet != dictForm)
            {
                try
                {
                    static Grammar::WordAnalyzer analyzer; // Lua-locked (#329)
                    const auto analysis = analyzer.analyze(snippet);
                    if (analysis.conjugation)
                    {
                        const auto &c = *analysis.conjugation;
                        if (c.formality == "polite")
                        {
                            inflectionLabel += "polite";
                        }
                        if (c.polarity == "negative")
                        {
                            inflectionLabel += inflectionLabel.empty() ? "negative" : " negative";
                        }
                        if (c.tense == "past")
                        {
                            inflectionLabel += inflectionLabel.empty() ? "past" : " past";
                        }
                        if (inflectionLabel.empty() && !c.form_type.empty() && c.form_type != "plain")
                        {
                            inflectionLabel = c.form_type;
                        }
                    }
                }
                catch (const std::exception &)
                {
                    // No analysis, no bracket — the header still stands.
                }
            }

            cardModel = KaiwaUI::buildWordCardModel(snippet, dictForm, dictReading, gloss,
                                                    constructionFinder.find(snippet), inflectionLabel);
            if (hasWordInfo)
            {
                cachedFor = snippet; // only pin the cache once the entry is in
            }
        }

        constexpr float kHeaderScale = 2.0f;
        const float labelSize = ImGui::GetFontSize() * 0.75f;
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const ImU32 bracketColour = ImGui::GetColorU32(ImGuiCol_Text);
        const ImU32 labelColour = ImGui::GetColorU32(ImGuiCol_TextDisabled);

        // Room for the over-bracket above the headline.
        const bool hasStem = cardModel.stem.to > cardModel.stem.from;
        if (hasStem)
        {
            ImGui::Dummy(ImVec2(0.0f, 6.0f));
        }

        ImGui::SetWindowFontScale(kHeaderScale);
        const ImVec2 headPos = ImGui::GetCursorScreenPos();
        ImGui::TextUnformatted(cardModel.surface.c_str());
        const float headBottom = ImGui::GetItemRectMax().y;

        // X position of a codepoint boundary, measured with the header font
        // still active so the metrics match what was just drawn.
        const auto xAt = [&](std::size_t cp)
        {
            const std::string prefix = KaiwaUI::cardUtf8Prefix(cardModel.surface, cp);
            return headPos.x + ImGui::CalcTextSize(prefix.c_str()).x;
        };

        // Over-bracket on the stem.
        if (hasStem)
        {
            const float x1 = xAt(cardModel.stem.from) + 1.0f;
            const float x2 = xAt(cardModel.stem.to) - 1.0f;
            const float y = headPos.y - 3.0f;
            draw->AddLine(ImVec2(x1, y), ImVec2(x2, y), bracketColour, 1.5f);
            draw->AddLine(ImVec2(x1, y), ImVec2(x1, y + 5.0f), bracketColour, 1.5f);
            draw->AddLine(ImVec2(x2, y), ImVec2(x2, y + 5.0f), bracketColour, 1.5f);
        }

        // Under-brackets with the construction name beneath.
        float labelBottom = headBottom;
        for (const auto &span : cardModel.constructions)
        {
            const float x1 = xAt(span.from) + 1.0f;
            const float x2 = xAt(span.to) - 1.0f;
            const float y = headBottom + 2.0f;
            draw->AddLine(ImVec2(x1, y), ImVec2(x2, y), bracketColour, 1.5f);
            draw->AddLine(ImVec2(x1, y), ImVec2(x1, y - 5.0f), bracketColour, 1.5f);
            draw->AddLine(ImVec2(x2, y), ImVec2(x2, y - 5.0f), bracketColour, 1.5f);
            if (!span.label.empty())
            {
                const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, span.label.c_str());
                draw->AddText(nullptr, labelSize, ImVec2((x1 + x2 - textSize.x) * 0.5f, y + 2.0f), labelColour,
                              span.label.c_str());
                labelBottom = (std::max)(labelBottom, y + 2.0f + textSize.y);
            }
        }
        ImGui::SetWindowFontScale(1.0f);

        // Reading of the inflected form, beside the headline.
        if (!cardModel.inflectedReading.empty() && cardModel.inflectedReading != cardModel.surface)
        {
            ImGui::SameLine(0.0f, ImGui::GetFontSize() * 1.5f);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetTextLineHeight() * 0.35f);
            ImGui::TextDisabled("%s", cardModel.inflectedReading.c_str());
        }
        ImGui::NewLine();

        // Space the under-bracket labels consumed, so the next line clears them.
        if (labelBottom > headBottom)
        {
            ImGui::Dummy(ImVec2(0.0f, labelBottom - headBottom + 2.0f));
        }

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
            // Dictionary form + gloss, compact.
            if (!cardModel.dictionaryForm.empty() && cardModel.dictionaryForm != cardModel.surface)
            {
                ImGui::Spacing();
                ImGui::SetWindowFontScale(1.2f);
                ImGui::TextUnformatted(cardModel.dictionaryForm.c_str());
                ImGui::SetWindowFontScale(1.0f);
            }
            if (!cardModel.gloss.empty())
            {
                ImGui::TextWrapped("%s", cardModel.gloss.c_str());
            }
        }
    }

    ImGui::Spacing();

    if (hasWordInfo && ImGui::BeginTabBar("##card_tabs"))
    {
        if (ImGui::BeginTabItem("Word"))
        {
            // Every matched entry: ruby-annotated readings over the scanned
            // form (#289 §3), then the meanings. Ranked direct-hit first
            // (#337), so the entry the header summarised is also the first
            // one here.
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
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Kanji"))
        {
            // Stroke-order diagrams (#194) for every distinct kanji across
            // the matched entries' spellings; characters KanjiVG lacks draw
            // nothing and reserve no space.
            std::unordered_set<uint32_t> seenCp;
            bool anyDrawn = false;
            for (const auto &wordInfo : info.getWords())
            {
                for (const auto &kanjiForm : wordInfo.getKanji())
                {
                    for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(kanjiForm))
                    {
                        if (cp < 0x4E00 || !seenCp.insert(static_cast<uint32_t>(cp)).second)
                        {
                            continue; // kana/punctuation, or already shown
                        }
                        if (anyDrawn)
                        {
                            ImGui::SameLine();
                        }
                        anyDrawn |= KaiwaUI::drawKanjiStrokes(static_cast<uint32_t>(cp), 110.0f);
                    }
                }
            }
            if (!anyDrawn)
            {
                ImGui::TextDisabled("No stroke data for this word.");
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Examples"))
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
                                              ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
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