#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <cstdint>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "kaiwa_snippet.hh"
#include "kanji_stroke_widget.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"
#include "nihongo/unicode_convert.hh"

#include "metrics/profiler.hh"
#include "window_show.hh"

namespace ui = KaiwaUI::Text;

namespace
{
/// The window's state: touched on the UI thread only.
struct DictionarySearchState
{
    char queryBuf[256] = {};
    std::vector<WordInfo> results;
    int32_t selectedIndex = -1;
    /// The status line, kept as a phrase key and its values and put
    /// together when drawn, so it follows a change of language
    /// (spec 024). Empty key: no status line.
    std::string statusKey;
    std::string statusQuery;
    int64_t statusCount = 0;
    /// Counts the searches asked for: an answer for an older one is dropped,
    /// so the newest search wins however the lane orders the answers.
    uint32_t generation = 0;
};

DictionarySearchState state = {{0}, {}, -1, ui::key("dictionary.status.ready"), {}, 0, 0};

/// What a search found, built on the Local lane.
struct SearchAnswer
{
    std::vector<WordInfo> results;
    const char *statusKey = nullptr;
    std::string statusQuery;
};

/// On the Local lane: the entries whose writing, reading or meaning is
/// @p query, the first 64 of them filled in.
SearchAnswer findEntries(const std::string &query)
{
    Kaiwa::Metrics::SqlRequestScope requestMetrics("dictionary-window");
    SearchAnswer out;

    // Held only for these queries, so a hover lookup in flight can delay a
    // search but never interleave with it — the statement caches are shared
    // and not thread-safe (#328). WordInfo reads under this same hold.
    auto search = SnippetProcessor::get().lockSearch();
    if (!search || !search->jmdict)
    {
        out.statusKey = ui::key("dictionary.status.unavailable");
        return out;
    }

    std::vector<uint32_t> ids = search->jmdict->id_by_kanji(query);
    auto readingIds = search->jmdict->id_by_reading(query);
    ids.insert(ids.end(), readingIds.begin(), readingIds.end());
    auto glossIds = search->jmdict->id_by_glossary(query);
    ids.insert(ids.end(), glossIds.begin(), glossIds.end());

    std::set<uint32_t> uniqueIds(ids.begin(), ids.end());
    if (uniqueIds.empty())
    {
        out.statusKey = ui::key("dictionary.status.no_results");
        out.statusQuery = query;
        return out;
    }

    constexpr std::size_t kMaxResults = 64;
    std::size_t count = 0;
    out.results.reserve((std::min)(uniqueIds.size(), kMaxResults));
    for (uint32_t id : uniqueIds)
    {
        out.results.emplace_back(id, false);
        if (++count >= kMaxResults)
        {
            break;
        }
    }
    out.statusKey = ui::key("dictionary.status.results");
    return out;
}

/// Starts a search for @p queryText. Three lookups and up to 64 entries of
/// three queries each ran in the frame on Enter until 2026-10-06; they run
/// on the Local lane now, and the window says "Searching…" until the answer
/// is back.
void performSearch(const std::string &queryText)
{
    const uint32_t generation = ++state.generation;
    state.results.clear();
    state.selectedIndex = -1;
    state.statusKey.clear();

    std::string query = queryText;
    auto trimPos = query.find_first_not_of(" \t\n\r");
    if (trimPos == std::string::npos)
    {
        state.statusKey = ui::key("dictionary.status.empty");
        return;
    }
    auto trimEnd = query.find_last_not_of(" \t\n\r");
    query = query.substr(trimPos, trimEnd - trimPos + 1);

    state.statusKey = ui::key("dictionary.status.searching");
    KaiwaUI::Tasks::run(
        [query, generation]
        {
            auto found = std::make_shared<SearchAnswer>(findEntries(query));
            KaiwaUI::Tasks::post(
                [found, generation]
                {
                    if (generation != state.generation)
                    {
                        return;
                    }
                    state.results = std::move(found->results);
                    state.selectedIndex = state.results.empty() ? -1 : 0;
                    state.statusKey = found->statusKey;
                    state.statusQuery = found->statusQuery;
                    state.statusCount = static_cast<int64_t>(state.results.size());
                });
        });
}
} // namespace

void drawKaiwa_dictionaryWindow()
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

    // Position + size only when the window was just activated (coming from Idle,
    // where opacity is 0). Afterwards leave the position alone so the window can
    // be dragged freely by its title bar.
    if (glfwGetWindowOpacity(overlayWindow) < 0.5f)
    {
        glfwSetWindowSize(overlayWindow, 600, 400);
        centerWindowOnCursorMonitor(overlayWindow, 600, 400);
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
    ImGui::SetNextWindowSize(ImVec2(600, 400), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kInnerFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    // UI-IMGUI-005: its own id — see settings_window.cc for what the three
    // screens sharing Begin("KaiwaLens") were sharing.
    ImGui::Begin(ui::label("dictionary.title", "KaiwaLensDictionary"), nullptr, kInnerFlags);

    if (ImGui::BeginChild("FillContent", ImGui::GetContentRegionAvail(), ImGuiChildFlags_None, ImGuiWindowFlags_None))
    {
        if (ImGui::BeginTabBar("MainTabs"))
        {
            if (ImGui::BeginTabItem(ui::label("dictionary.tab.search")))
            {
                auto computeSingleLineWidth = [](const std::string &text)
                {
                    const ImGuiStyle &style = ImGui::GetStyle();
                    ImVec2 size = ImGui::CalcTextSize(text.c_str(), text.c_str() + text.size());
                    float width = size.x + style.FramePadding.x * 2.0f;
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
                    ImVec2 size = ImGui::CalcTextSize(text.c_str(), text.c_str() + text.size(), false, -1.0f);
                    float avail = ImGui::GetContentRegionAvail().x;
                    float width = size.x + style.FramePadding.x * 2.0f;
                    if (avail > 0.0f)
                    {
                        width = (std::min)(width, avail);
                    }
                    float minWidth = ImGui::GetFrameHeight() * 3.0f;
                    width = (std::max)(width, minWidth);
                    float height = size.y + style.FramePadding.y * 2.0f;
                    float minHeight = ImGui::GetTextLineHeightWithSpacing() * 2.0f;
                    height = (std::max)(height, minHeight);
                    return ImVec2(width, height);
                };

                auto buildSummary = [](const WordInfo &word)
                {
                    std::string summary;
                    if (!word.getKanji().empty())
                    {
                        summary = word.getKanji().front();
                    }
                    else if (!word.getReadings().empty())
                    {
                        summary = word.getReadings().front();
                    }
                    else
                    {
                        summary = ui::fill("dictionary.entry", {{"id", std::to_string(word.getId())}});
                    }

                    if (!word.getMeanings().empty())
                    {
                        summary.append(" — ");
                        summary.append(word.getMeanings().front());
                    }

                    return summary;
                };

                ImGui::TextUnformatted(ui::tr("dictionary.enter_query"));
                ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue;
                ImGuiStyle &style = ImGui::GetStyle();
                ImVec2 avail = ImGui::GetContentRegionAvail();
                ImVec2 btn = ImGui::CalcTextSize(ui::tr("dictionary.search"));
                btn.x += style.FramePadding.x * 2.0f;
                btn.y = ImGui::GetFrameHeight();

                float inputWidth = avail.x - btn.x - style.ItemSpacing.x;
                if (inputWidth < 100.0f)
                {
                    inputWidth = 100.0f;
                }

                ImGui::SetNextItemWidth(inputWidth);
                bool submitted = ImGui::InputText("##query", state.queryBuf, sizeof(state.queryBuf), flags);
                ImGui::SameLine();
                ImGui::SetWindowFontScale(0.5f);
                bool clicked = ImGui::Button(ui::label("dictionary.search"), btn);
                ImGui::SetWindowFontScale(1.0f);

                if (submitted || clicked)
                {
                    performSearch(state.queryBuf);
                }

                ImGui::Spacing();
                if (!state.statusKey.empty())
                {
                    // plural() fills a plain phrase too: one call for every status.
                    ImGui::TextUnformatted(
                        ui::plural(state.statusKey, state.statusCount, {{"query", state.statusQuery}}).c_str());
                }

                if (!state.results.empty())
                {
                    ImGui::Separator();
                    ImGui::TextUnformatted(ui::tr("dictionary.results"));
                    ImGui::BeginChild("ResultsList", ImVec2(0, 150.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_None);
                    for (std::size_t i = 0; i < state.results.size(); ++i)
                    {
                        const auto &wordInfo = state.results[i];
                        std::string summary = buildSummary(wordInfo);
                        std::string label = summary + "##Result" + std::to_string(i);
                        if (ImGui::Selectable(label.c_str(), state.selectedIndex == static_cast<int32_t>(i)))
                        {
                            state.selectedIndex = static_cast<int32_t>(i);
                        }
                    }
                    ImGui::EndChild();
                }

                if (state.selectedIndex >= 0 && state.selectedIndex < static_cast<int32_t>(state.results.size()))
                {
                    ImGui::Separator();
                    auto &wordInfo = state.results[static_cast<std::size_t>(state.selectedIndex)];
                    ImGui::TextUnformatted(
                        ui::fill("dictionary.entry", {{"id", std::to_string(wordInfo.getId())}}).c_str());

                    // Stroke-order diagrams (#194), one per kanji in the
                    // entry's first spelling. drawKanjiStrokes draws nothing
                    // for characters KanjiVG lacks, so kana and rare kanji
                    // cost only the (cached) lookup.
                    if (!wordInfo.getKanji().empty())
                    {
                        const auto codepoints = UnicodeConvert::detail::utf8ToUtf32(wordInfo.getKanji().front());
                        bool anyDrawn = false;
                        for (const char32_t cp : codepoints)
                        {
                            if (anyDrawn)
                            {
                                ImGui::SameLine();
                            }
                            if (KaiwaUI::drawKanjiStrokes(static_cast<uint32_t>(cp), 96.0f))
                            {
                                anyDrawn = true;
                                if (ImGui::IsItemHovered())
                                {
                                    KaiwaUI::drawKanjiZoom(static_cast<uint32_t>(cp), ImGui::GetItemRectMin());
                                }
                            }
                        }
                    }

                    if (!wordInfo.getReadings().empty())
                    {
                        ImGui::Spacing();
                        ImGui::TextUnformatted(ui::tr("dictionary.readings"));
                        ImGui::Indent();
                        std::size_t idx = 0;
                        for (const auto &reading : wordInfo.getReadings())
                        {
                            ImGui::PushID(static_cast<int32_t>(idx++));
                            float width = computeSingleLineWidth(reading);
                            ImGui::SetNextItemWidth(width);
                            ImGui::InputText("##Reading", const_cast<char *>(reading.c_str()), reading.size() + 1,
                                             ImGuiInputTextFlags_ReadOnly);
                            ImGui::PopID();
                        }
                        ImGui::Unindent();
                    }

                    if (!wordInfo.getMeanings().empty())
                    {
                        ImGui::Spacing();
                        ImGui::TextUnformatted(ui::tr("dictionary.meanings"));
                        ImGui::Indent();
                        std::size_t idx = 0;
                        for (const auto &meaning : wordInfo.getMeanings())
                        {
                            ImGui::PushID(static_cast<int32_t>(idx++));
                            ImVec2 size = computeMultilineSize(meaning);
                            ImGui::InputTextMultiline(
                                "##Meaning", const_cast<char *>(meaning.c_str()), meaning.size() + 1, size,
                                ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
                            ImGui::PopID();
                        }
                        ImGui::Unindent();
                    }

                    if (!wordInfo.getExamples().empty())
                    {
                        ImGui::Spacing();
                        ImGui::TextUnformatted(ui::tr("dictionary.examples"));
                        ImGui::Indent();
                        std::size_t idx = 0;
                        for (const auto &example : wordInfo.getExamples())
                        {
                            ImGui::PushID(static_cast<int32_t>(idx++));
                            const std::string text = example.translation.empty()
                                                         ? example.japanese
                                                         : example.japanese + "\n" + example.translation;
                            ImVec2 size = computeMultilineSize(text);
                            size.y = (std::max)(size.y, ImGui::GetTextLineHeightWithSpacing() * 4.0f);
                            ImGui::InputTextMultiline(
                                "##Example", const_cast<char *>(text.c_str()), text.size() + 1, size,
                                ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
                            ImGui::Spacing();
                            ImGui::PopID();
                        }
                        ImGui::Unindent();
                    }
                }

                ImGui::EndTabItem();
            }

            // Tab 2: Empty (placeholder)
            if (ImGui::BeginTabItem(ui::label("dictionary.tab.empty")))
            {
                // intentionally empty for now
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }
    }
    ImGui::EndChild(); // FillContent

    ImGui::End();
}
