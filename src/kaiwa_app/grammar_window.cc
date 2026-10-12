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
#include <cstdint>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <optional>
#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "logger/log.hpp"
#include "ui_tasks.hh"
#include "ui_text.hh"

#include "metrics/profiler.hh"
#include "window_show.hh"

namespace ui = KaiwaUI::Text;

namespace
{
struct GrammarAnalysisState
{
    char inputBuf[256] = {0};
    std::optional<Grammar::WordAnalysisResult> result;
    /// A phrase key, looked up when drawn, so the status follows a change
    /// of language (spec 024). Empty: no status line.
    std::string statusKey{ui::key("grammar.status.ready")};
    bool analysisRequested = false;
    std::string pendingWord; ///< Analysed as soon as the analyzer is available.
    /// Counts the words asked for: an answer for an older one is dropped,
    /// so the newest word wins.
    uint32_t generation = 0;
};

static GrammarAnalysisState s_state;

// Constructing a WordAnalyzer opens the corpus and loads the Lua modules.
// Build it on a worker thread when the grammar window is first opened
// rather than during static initialisation, which charged that cost to
// every launch before main() had even started.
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

/// Analyses @p word on the Local lane. analyze() asks Lua and the corpus,
/// and ran in the frame until 2026-10-06 (owner: the UI thread only draws).
/// The analyzer is used from that lane alone - word_analyzer.hh: an
/// instance is not shared across threads - and outlives it, being never
/// reset once loaded.
void startAnalysis(Grammar::WordAnalyzer *analyzer, std::string word)
{
    const uint32_t generation = ++s_state.generation;
    s_state.statusKey = ui::key("grammar.status.analyzing");
    KaiwaUI::Tasks::run(
        [analyzer, word = std::move(word), generation]
        {
            auto result = std::make_shared<Grammar::WordAnalysisResult>(analyzer->analyze(word));
            KaiwaUI::Tasks::post(
                [result, generation]
                {
                    if (generation != s_state.generation)
                    {
                        return;
                    }
                    s_state.result = std::move(*result);
                    s_state.statusKey.clear();
                });
        });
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
        restoreAndShow(overlayWindow);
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

    // Hand the queued word over once the analyzer has finished loading.
    if (!s_state.pendingWord.empty())
    {
        if (analyzer != nullptr)
        {
            startAnalysis(analyzer, std::move(s_state.pendingWord));
            s_state.pendingWord.clear();
        }
        else
        {
            s_state.statusKey = ui::key("grammar.status.loading");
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
        int32_t fbW = 0, fbH = 0, wW = 0, wH = 0;
        glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
        glfwGetWindowSize(overlayWindow, &wW, &wH);
        if (fbW <= 0 || fbH <= 0 || wW <= 0 || wH <= 0)
        {
            return;
        }
    }

    kaiwaClearToGround();
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kInnerFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
                                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                         ImGuiWindowFlags_NoSavedSettings;

    ImGui::Begin(ui::label("grammar.title", "KaiwaLensGrammar"), nullptr, kInnerFlags);

    ImGui::SetWindowFontScale(0.5f);
    const float bodySize = ImGui::GetFont()->LegacySize * 0.5f;
    if (ImGui::BeginChild("FillContent", ImGui::GetContentRegionAvail(), ImGuiChildFlags_None, ImGuiWindowFlags_None))
    {
        ImGui::SetWindowFontScale(1.0f);
        ImGui::PushFont(ImGui::GetFont(), bodySize);
        if (ImGui::BeginTabBar("GrammarTabs"))
        {
            // ─── Tab: Analyze ─────────────────────────────────
            if (ImGui::BeginTabItem(ui::label("grammar.tab.analyze")))
            {
                ImGui::TextUnformatted(ui::tr("grammar.enter_word"));

                ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue;
                ImGuiStyle &style = ImGui::GetStyle();
                ImVec2 avail = ImGui::GetContentRegionAvail();
                ImVec2 btnSize = ImGui::CalcTextSize(ui::tr("grammar.analyze"));
                btnSize.x += style.FramePadding.x * 2.0f;
                btnSize.y = ImGui::GetFrameHeight();

                float inputWidth = avail.x - btnSize.x - style.ItemSpacing.x;
                if (inputWidth < 100.0f)
                {
                    inputWidth = 100.0f;
                }

                ImGui::SetNextItemWidth(inputWidth);
                bool submitted = ImGui::InputText("##grammarInput", s_state.inputBuf, sizeof(s_state.inputBuf), flags);
                ImGui::SameLine();
                bool clicked = ImGui::Button(ui::label("grammar.analyze"), btnSize);

                if (submitted || clicked)
                {
                    std::string word(s_state.inputBuf);
                    auto trimPos = word.find_first_not_of(" \t\n\r");
                    if (trimPos == std::string::npos)
                    {
                        s_state.statusKey = ui::key("grammar.status.empty");
                        s_state.result.reset();
                        s_state.pendingWord.clear();
                        ++s_state.generation; // an analysis in flight no longer answers anything
                    }
                    else
                    {
                        auto trimEnd = word.find_last_not_of(" \t\n\r");
                        word = word.substr(trimPos, trimEnd - trimPos + 1);
                        LOG_DEBUG("Analyzing word: {}", word);
                        s_state.pendingWord = word;
                        s_state.statusKey = ui::key("grammar.status.analyzing");
                    }
                }

                ImGui::Spacing();

                if (!s_state.statusKey.empty())
                {
                    ImGui::TextUnformatted(ui::tr(s_state.statusKey));
                }

                if (s_state.result.has_value())
                {
                    const auto &r = s_state.result.value();

                    ImGui::Separator();
                    ImGui::Spacing();

                    float labelWidth = 0;
                    for (const char *key :
                         {"grammar.field.input", "grammar.field.pos", "grammar.field.dictionary_form",
                          "grammar.field.note", "grammar.field.confidence", "grammar.field.tense",
                          "grammar.field.polarity", "grammar.field.formality", "grammar.field.form_type"})
                    {
                        labelWidth = std::max(labelWidth, ImGui::CalcTextSize(ui::tr(key)).x);
                    }

                    // ── Summary section ────────────────────────────
                    auto drawField = [&](const char *key, const std::string &value)
                    {
                        if (value.empty())
                        {
                            return;
                        }
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextUnformatted(ui::tr(key));
                        ImGui::TableSetColumnIndex(1);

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
                        ImGui::InputText(("##" + std::string(key)).c_str(), const_cast<char *>(value.c_str()),
                                         value.size() + 1, ImGuiInputTextFlags_ReadOnly);
                    };

                    if (ImGui::BeginTable("GrammarSummary", 2, ImGuiTableFlags_SizingFixedFit))
                    {
                        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, labelWidth);
                        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);
                        drawField(ui::key("grammar.field.input"), r.input);
                        drawField(ui::key("grammar.field.pos"), ui::term("grammar.term.", r.pos));
                        drawField(ui::key("grammar.field.dictionary_form"), r.dictionary_form);

                        if (!r.note.empty())
                        {
                            // The analyzer's own diagnostic, in English: shown as it
                            // came, as detail (research R17 F11).
                            drawField(ui::key("grammar.field.note"), r.note);
                        }

                        if (r.confidence.has_value())
                        {
                            const std::string confStr =
                                ui::fill("common.percent",
                                         {{"value", ui::number(static_cast<int64_t>(r.confidence.value() * 100))}});
                            drawField(ui::key("grammar.field.confidence"), confStr);
                        }

                        ImGui::EndTable();
                    }

                    // ── Conjugation details ────────────────────────
                    if (r.conjugation.has_value())
                    {
                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::TextUnformatted(ui::tr("grammar.details"));
                        if (ImGui::BeginTable("GrammarDetails", 2, ImGuiTableFlags_SizingFixedFit))
                        {
                            ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, labelWidth);
                            ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);

                            const auto &conj = r.conjugation.value();
                            drawField(ui::key("grammar.field.tense"), ui::term("grammar.term.", conj.tense));
                            drawField(ui::key("grammar.field.polarity"), ui::term("grammar.term.", conj.polarity));
                            drawField(ui::key("grammar.field.formality"), ui::term("grammar.term.", conj.formality));
                            drawField(ui::key("grammar.field.form_type"), ui::term("grammar.term.", conj.form_type));

                            ImGui::EndTable();
                        }
                    }
                }

                ImGui::EndTabItem();
            }

            // ─── Tab: Conjugation Table ───────────────────────
            if (ImGui::BeginTabItem(ui::label("grammar.tab.table")))
            {
                ImGui::SetItemTooltip("%s", ui::tr("grammar.tab.table_tip"));

                if (!s_state.result.has_value())
                {
                    ImGui::TextUnformatted(ui::tr("grammar.table.none"));
                }
                else
                {
                    const auto &r = s_state.result.value();

                    if (r.conjugation_table.empty())
                    {
                        ImGui::TextWrapped("%s",
                                           ui::fill("grammar.table.unavailable",
                                                    {{"word", r.input}, {"pos", ui::term("grammar.term.", r.pos)}})
                                               .c_str());
                    }
                    else
                    {
                        ImGui::TextUnformatted(
                            ui::fill("grammar.table.heading",
                                     {{"word", r.dictionary_form}, {"pos", ui::term("grammar.term.", r.pos)}})
                                .c_str());
                        ImGui::Spacing();

                        constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                                               ImGuiTableFlags_Resizable |
                                                               ImGuiTableFlags_SizingStretchProp;

                        if (ImGui::BeginTable("ConjTable", 2, tableFlags))
                        {
                            ImGui::TableSetupColumn(ui::tr("grammar.table.form"), ImGuiTableColumnFlags_WidthStretch,
                                                    0.4f);
                            ImGui::TableSetupColumn(ui::tr("grammar.table.conjugation"),
                                                    ImGuiTableColumnFlags_WidthStretch, 0.6f);
                            ImGui::TableHeadersRow();

                            for (const auto &form : r.conjugation_table)
                            {
                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::TextUnformatted(ui::term("grammar.term.", form.form_label).c_str());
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
        ImGui::PopFont();
    }
    ImGui::EndChild();

    ImGui::End();
}
