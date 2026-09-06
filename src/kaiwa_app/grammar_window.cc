/**
 * @file grammar_window.cc
 * @brief ImGui overlay window for Japanese word grammar analysis
 *
 * Provides an interactive grammar analysis UI using Grammar::WordAnalyzer.
 * Displays POS, dictionary form, conjugation info, and conjugation tables.
 * Activated via Ctrl+Alt+G hotkey (KaiwaMode::GrammarAnalysis).
 */

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <optional>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_theme.hpp"
#include "nihongo/grammar/word_analyzer.hpp"
#include "logger/log.hpp"

#include "metrics/profiler.hpp"

namespace
{
struct GrammarAnalysisState
{
    char inputBuf[256] = {0};
    std::optional<Grammar::WordAnalysisResult> result;
    std::string statusMessage{"Enter a Japanese word to analyze."};
    bool analysisRequested = false;
    std::string pendingWord; ///< Analysed as soon as the analyzer is available.
};

static GrammarAnalysisState s_state;

// Constructing a WordAnalyzer opens the corpus and preloads every table —
// seconds of I/O. Build it on a worker thread when the grammar window is
// first opened rather than during static initialisation, which charged that
// cost to every launch before main() had even started.
static std::unique_ptr<Grammar::WordAnalyzer> s_analyzer;
static std::future<std::unique_ptr<Grammar::WordAnalyzer>> s_analyzerLoad;

/// @return the analyzer, or nullptr while it is still being constructed.
/// Starts the background construction on the first call.
Grammar::WordAnalyzer *analyzerIfReady()
{
    if (s_analyzer)
    {
        return s_analyzer.get();
    }

    if (!s_analyzerLoad.valid())
    {
        LOG_DEBUG("Grammar: loading word analyzer in the background\n");
        s_analyzerLoad = std::async(std::launch::async, [] { return std::make_unique<Grammar::WordAnalyzer>(); });
    }

    if (s_analyzerLoad.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        s_analyzer = s_analyzerLoad.get();
        return s_analyzer.get();
    }

    return nullptr;
}
} // namespace

void drawKaiwa_grammarWindow()
{
    RECORD_CALL();
    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);

    // Always accept mouse input (OCR mode may have left pass-through enabled).
    if (glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH) == GLFW_TRUE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    }

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwRestoreWindow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }

    // Begin constructing the analyzer as soon as the window is opened.
    Grammar::WordAnalyzer *analyzer = analyzerIfReady();

    // If an external clipboard request wrote to inputBuf, trigger analysis
    if (s_state.analysisRequested)
    {
        s_state.analysisRequested = false;
        std::string word(s_state.inputBuf);
        if (!word.empty())
        {
            LOG_DEBUG("Grammar analysis requested for: {}", word);
            s_state.pendingWord = std::move(word);
        }
    }

    // Run the queued analysis once the analyzer has finished loading.
    if (!s_state.pendingWord.empty())
    {
        if (analyzer != nullptr)
        {
            s_state.result = analyzer->analyze(s_state.pendingWord);
            s_state.pendingWord.clear();
            s_state.statusMessage.clear();
        }
        else
        {
            s_state.statusMessage = "Loading dictionary...";
        }
    }

    // Position + size only when the window was just activated (coming from Idle,
    // where opacity is 0). Afterwards leave the position alone so the window can
    // be dragged freely by its title bar.
    if (glfwGetWindowOpacity(overlayWindow) < 0.5f)
    {
        glfwSetWindowSize(overlayWindow, 620, 480);
        centerWindowOnCursorMonitor(overlayWindow, 620, 480);
    }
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
    kaiwaClearToGround();
    ImGui::SetNextWindowSize(ImVec2(620, 480), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kInnerFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    ImGui::Begin("KaiwaLens - Grammar", nullptr, kInnerFlags);

    if (ImGui::BeginChild("FillContent", ImGui::GetContentRegionAvail(), false, ImGuiWindowFlags_None))
    {
        if (ImGui::BeginTabBar("GrammarTabs"))
        {
            // ─── Tab: Analyze ─────────────────────────────────
            if (ImGui::BeginTabItem("Analyze"))
            {
                ImGui::TextUnformatted("Enter Japanese word:");

                ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue;
                ImGuiStyle &style = ImGui::GetStyle();
                ImVec2 avail = ImGui::GetContentRegionAvail();
                ImVec2 btnSize = ImGui::CalcTextSize("Analyze");
                btnSize.x += style.FramePadding.x * 2.0f;
                btnSize.y = ImGui::GetFrameHeight();

                float inputWidth = avail.x - btnSize.x - style.ItemSpacing.x;
                if (inputWidth < 100.0f)
                {
                    inputWidth = 100.0f;
                }

                ImGui::SetNextItemWidth(inputWidth);
                bool submitted =
                    ImGui::InputText("##grammarInput", s_state.inputBuf, IM_ARRAYSIZE(s_state.inputBuf), flags);
                ImGui::SameLine();
                ImGui::SetWindowFontScale(0.5f);
                bool clicked = ImGui::Button("Analyze", btnSize);
                ImGui::SetWindowFontScale(1.0f);

                if (submitted || clicked)
                {
                    std::string word(s_state.inputBuf);
                    auto trimPos = word.find_first_not_of(" \t\n\r");
                    if (trimPos == std::string::npos)
                    {
                        s_state.statusMessage = "Please enter a word.";
                        s_state.result.reset();
                    }
                    else
                    {
                        auto trimEnd = word.find_last_not_of(" \t\n\r");
                        word = word.substr(trimPos, trimEnd - trimPos + 1);
                        LOG_DEBUG("Analyzing word: {}", word);
                        s_state.pendingWord = word;
                        s_state.statusMessage = "Analyzing...";
                    }
                }

                ImGui::Spacing();

                if (!s_state.statusMessage.empty())
                {
                    ImGui::TextUnformatted(s_state.statusMessage.c_str());
                }

                if (s_state.result.has_value())
                {
                    const auto &r = s_state.result.value();

                    ImGui::Separator();
                    ImGui::Spacing();

                    // ── Summary section ────────────────────────────
                    auto drawField = [&](const char *label, const std::string &value)
                    {
                        if (value.empty())
                        {
                            return;
                        }
                        ImGui::TextUnformatted(label);
                        ImGui::SameLine();

                        const ImGuiStyle &st = ImGui::GetStyle();
                        ImVec2 textSize = ImGui::CalcTextSize(value.c_str(), value.c_str() + value.size());
                        float width = textSize.x + st.FramePadding.x * 2.0f;
                        float availW = ImGui::GetContentRegionAvail().x;
                        if (availW > 0.0f)
                        {
                            width = (std::min)(width, availW);
                        }
                        float minW = ImGui::GetFrameHeight() + st.FramePadding.x * 2.0f;
                        width = (std::max)(width, minW);
                        ImGui::SetNextItemWidth(width);
                        ImGui::InputText(("##" + std::string(label)).c_str(), const_cast<char *>(value.c_str()),
                                         value.size() + 1, ImGuiInputTextFlags_ReadOnly);
                    };

                    drawField("Input:", r.input);
                    drawField("Part of Speech:", r.pos);
                    drawField("Dictionary Form:", r.dictionary_form);

                    if (!r.note.empty())
                    {
                        drawField("Note:", r.note);
                    }

                    if (r.confidence.has_value())
                    {
                        std::string confStr = std::to_string(static_cast<int>(r.confidence.value() * 100)) + "%";
                        drawField("Confidence:", confStr);
                    }

                    // ── Conjugation details ────────────────────────
                    if (r.conjugation.has_value())
                    {
                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::TextUnformatted("Conjugation Details");
                        ImGui::Indent();

                        const auto &conj = r.conjugation.value();
                        drawField("Tense:", conj.tense);
                        drawField("Polarity:", conj.polarity);
                        drawField("Formality:", conj.formality);
                        drawField("Form Type:", conj.form_type);

                        ImGui::Unindent();
                    }
                }

                ImGui::EndTabItem();
            }

            // ─── Tab: Conjugation Table ───────────────────────
            if (ImGui::BeginTabItem("Conjugation Table"))
            {
                ImGui::SetItemTooltip("Full conjugation reference table");

                if (!s_state.result.has_value())
                {
                    ImGui::TextUnformatted("Run an analysis first to see conjugation table.");
                }
                else
                {
                    const auto &r = s_state.result.value();

                    if (r.conjugation_table.empty())
                    {
                        ImGui::TextWrapped("No conjugation table available for \"%s\" (%s).", r.input.c_str(),
                                           r.pos.c_str());
                    }
                    else
                    {
                        ImGui::Text("Conjugations for: %s (%s)", r.dictionary_form.c_str(), r.pos.c_str());
                        ImGui::Spacing();

                        constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                                               ImGuiTableFlags_Resizable |
                                                               ImGuiTableFlags_SizingStretchProp;

                        if (ImGui::BeginTable("ConjTable", 2, tableFlags))
                        {
                            ImGui::TableSetupColumn("Form", ImGuiTableColumnFlags_WidthStretch, 0.4f);
                            ImGui::TableSetupColumn("Conjugation", ImGuiTableColumnFlags_WidthStretch, 0.6f);
                            ImGui::TableHeadersRow();

                            for (const auto &form : r.conjugation_table)
                            {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::TextUnformatted(form.form_label.c_str());
                                ImGui::TableSetColumnIndex(1);
                                ImGui::TextUnformatted(form.conjugation.c_str());
                            }
                            ImGui::EndTable();
                        }
                    }
                }

                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }
    }
    ImGui::EndChild();

    ImGui::End();
    ImGui::Render();

    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
