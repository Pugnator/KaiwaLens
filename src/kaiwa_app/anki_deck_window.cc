#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include <algorithm>
#include <string>
#include <vector>
#include <cstdint>

#include "kaiwa_app.hpp"
#include "imgui_html.hpp"
#include <nihongo/anki/ankiconnect_api.h>
#include "logger/log.hpp"
#include <settings/manager.hpp>
#include <filesystem>

using enum AcErrorCode;
using enum AcStatus;
using enum AcLogLevel;

namespace
{
// ─── Persistent state across frames ───
static bool initialized = false;
static AcHandle ankiCtx = nullptr;
static std::vector<std::string> deckNames;
static std::vector<bool> deckSelected;
static std::string statusMsg;
static bool connectionOk = false;

// Card preview state
static bool showCardPreview = false;
static AcStudyItem *previewItem = nullptr;
static std::string previewDeck;

void cleanup()
{
    if (previewItem)
    {
        ac_free_item(previewItem);
        previewItem = nullptr;
    }
    if (ankiCtx)
    {
        ac_destroy(ankiCtx);
        ankiCtx = nullptr;
    }
    deckNames.clear();
    deckSelected.clear();
    initialized = false;
    showCardPreview = false;
    connectionOk = false;
    statusMsg.clear();
}

void refreshDecks()
{
    if (!ankiCtx)
    {
        LOG_DEBUG("[AnkiDeck] refreshDecks: ankiCtx is null\n");
        return;
    }

    char **names = nullptr;
    int count = ac_get_deck_names(ankiCtx, &names);
    LOG_DEBUG("[AnkiDeck] refreshDecks: ac_get_deck_names returned count={}\n", count);
    deckNames.clear();
    deckSelected.clear();

    if (count > 0)
    {
        deckNames.reserve(count);
        deckSelected.resize(count, false);
        for (int i = 0; i < count; ++i)
        {
            deckNames.emplace_back(names[i]);
            LOG_DEBUG("[AnkiDeck]   deck[{}]: \"{}\"\n", i, names[i]);
        }
        ac_free_strings(names, count);
        statusMsg = std::to_string(count) + " deck(s) loaded.";
    }
    else if (count == 0)
    {
        statusMsg = "No decks found in Anki.";
    }
    else
    {
        LOG_DEBUG("[AnkiDeck] refreshDecks: FAILED (count={})\n", count);
        statusMsg = "Failed to fetch decks. Is Anki running?";
    }
}

// Log callback: forward library logs to app logger
void ankiLogCallback(int level, const char *message, void * /*user_data*/)
{
    if (!message)
    {
        return;
    }
    switch (static_cast<AcLogLevel>(level))
    {
    case AC_LOG_ERROR:
        LOG_DEBUG("[AnkiLib:ERR] {}\n", message);
        break;
    case AC_LOG_WARN:
        LOG_DEBUG("[AnkiLib:WRN] {}\n", message);
        break;
    case AC_LOG_INFO:
        LOG_DEBUG("[AnkiLib:INF] {}\n", message);
        break;
    case AC_LOG_DEBUG:
        LOG_DEBUG("[AnkiLib:DBG] {}\n", message);
        break;
    default:
        LOG_DEBUG("[AnkiLib:???] {}\n", message);
        break;
    }
}

void initAnki()
{
    LOG_DEBUG("[AnkiDeck] initAnki: creating context...\n");
    auto ankiDbPath =
        (std::filesystem::path(Settings::getMainDatabasePath()).parent_path() / "ankiconnect.db3").string();
    LOG_DEBUG("[AnkiDeck] initAnki: DB path={}\n", ankiDbPath);
    ankiCtx = ac_create(ankiDbPath.c_str());
    if (!ankiCtx)
    {
        LOG_DEBUG("[AnkiDeck] initAnki: ac_create FAILED\n");
        statusMsg = "Failed to create AnkiConnect context.";
        return;
    }

    // Wire log callback so importer/worker logs appear in log.txt
    ac_set_log_callback(ankiCtx, ankiLogCallback, nullptr);

    LOG_DEBUG("[AnkiDeck] initAnki: checking connection...\n");
    AcStatus st = ac_check_connection(ankiCtx);
    LOG_DEBUG("[AnkiDeck] initAnki: ac_check_connection returned {}\n", static_cast<int>(st));
    if (st == AC_STATUS_CONNECTED)
    {
        connectionOk = true;
        int ver = ac_get_version(ankiCtx);
        LOG_DEBUG("[AnkiDeck] initAnki: connected, version={}\n", ver);
        statusMsg = "Connected (AnkiConnect v" + std::to_string(ver) + ")";
        refreshDecks();
    }
    else
    {
        connectionOk = false;
        LOG_DEBUG("[AnkiDeck] initAnki: NOT connected\n");
        statusMsg = "Disconnected — is Anki running with AnkiConnect?";
    }
}

void loadPreviewCard(const std::string &deckName)
{
    if (!ankiCtx)
    {
        LOG_DEBUG("[AnkiDeck] loadPreviewCard: ankiCtx is null, aborting\n");
        return;
    }

    LOG_DEBUG("[AnkiDeck] loadPreviewCard: deck=\"{}\"\n", deckName);

    // Check how many items are already in local DB for this deck
    int localCount = ac_get_item_count(ankiCtx, deckName.c_str());
    LOG_DEBUG("[AnkiDeck] local item count for deck \"{}\": {}\n", deckName, localCount);

    // Import one card from that deck to have local data
    // Try multiple query strategies — AnkiConnect findNotes can be picky
    // about deck name quoting when names contain spaces or special chars
    std::vector<std::string> queries = {
        "deck:\"" + deckName + "\"",        // deck:"Name"  (standard)
        "\"deck:" + deckName + "\"",        // "deck:Name"  (full-phrase)
        "deck:\"" + deckName + "\" card:1", // with card:1 filter
        "deck:\"" + deckName + "*\"",       // wildcard for sub-decks
    };

    bool imported = false;
    for (size_t qi = 0; qi < queries.size() && !imported; ++qi)
    {
        const auto &query = queries[qi];
        LOG_DEBUG("[AnkiDeck] ac_import_due attempt {}/{}: query=\"{}\"\n", qi + 1, queries.size(), query);
        AcErrorCode err = ac_import_due(ankiCtx, query.c_str(), 1);
        LOG_DEBUG("[AnkiDeck] ac_import_due returned: {}\n", static_cast<int>(err));

        if (err == AC_OK)
        {
            LOG_DEBUG("[AnkiDeck] waiting for import to complete...\n");
            while (ac_is_busy(ankiCtx))
            {
            }

            AcResult lastResult = ac_get_last_result(ankiCtx);
            const char *lastErr = ac_get_last_error(ankiCtx);
            LOG_DEBUG("[AnkiDeck] import done. last_result: error_code={}, count={}, note_id={}\n",
                      static_cast<int>(lastResult.error_code), lastResult.count, lastResult.note_id);
            if (lastErr && lastErr[0])
            {
                LOG_DEBUG("[AnkiDeck] last_error: \"{}\"\n", lastErr);
            }

            if (lastResult.count > 0)
            {
                LOG_DEBUG("[AnkiDeck] query #{} succeeded with {} item(s)\n", qi + 1, lastResult.count);
                imported = true;
            }
            else
            {
                LOG_DEBUG("[AnkiDeck] query #{} returned 0 items, trying next...\n", qi + 1);
            }
        }
        else
        {
            LOG_DEBUG("[AnkiDeck] ac_import_due FAILED: err={}\n", static_cast<int>(err));
        }
    }

    // Recheck local count after import attempts
    int afterCount = ac_get_item_count(ankiCtx, deckName.c_str());
    LOG_DEBUG("[AnkiDeck] local item count after import: {}\n", afterCount);

    // Also check with no filter to see total items
    int totalAll = ac_get_item_count(ankiCtx, nullptr);
    LOG_DEBUG("[AnkiDeck] total local items (all decks): {}\n", totalAll);

    // Now try getting the first session item filtered by the deck we just imported
    AcSessionConfig cfg{};
    cfg.seed = 1;
    cfg.limit = 1;
    cfg.deck_filter = deckName.c_str();
    cfg.tag_filter = nullptr;

    LOG_DEBUG("[AnkiDeck] ac_get_session_items: seed={}, limit={}, deck_filter=\"{}\"\n", cfg.seed, cfg.limit,
              deckName);

    int outCount = 0;
    AcStudyItem *items = ac_get_session_items(ankiCtx, &cfg, &outCount);
    LOG_DEBUG("[AnkiDeck] ac_get_session_items returned: items={}, outCount={}\n", (items ? "non-null" : "null"),
              outCount);

    // If deck filter returned nothing, try without filter (maybe stored deck name differs)
    if ((!items || outCount == 0) && afterCount == 0 && totalAll > 0)
    {
        LOG_DEBUG("[AnkiDeck] trying session query WITHOUT deck filter...\n");
        AcSessionConfig cfgAll{};
        cfgAll.seed = 1;
        cfgAll.limit = 5;
        cfgAll.deck_filter = nullptr;
        cfgAll.tag_filter = nullptr;
        int allCount = 0;
        AcStudyItem *allItems = ac_get_session_items(ankiCtx, &cfgAll, &allCount);
        if (allItems && allCount > 0)
        {
            LOG_DEBUG("[AnkiDeck] unfiltered query returned {} items. Dumping stored deck names:\n", allCount);
            for (int di = 0; di < allCount; ++di)
            {
                LOG_DEBUG("[AnkiDeck]   item[{}]: deck=\"{}\", surface=\"{}\"\n", di,
                          allItems[di].deck ? allItems[di].deck : "<null>",
                          allItems[di].surface ? allItems[di].surface : "<null>");
            }
            ac_free_items(allItems, allCount);
        }
        else
        {
            LOG_DEBUG("[AnkiDeck] unfiltered query also returned 0\n");
        }
    }

    if (items && outCount > 0)
    {
        LOG_DEBUG("[AnkiDeck] preview item[0]: local_id={}, surface=\"{}\", deck=\"{}\", reading=\"{}\"\n",
                  items[0].local_id, items[0].surface ? items[0].surface : "<null>",
                  items[0].deck ? items[0].deck : "<null>", items[0].reading ? items[0].reading : "<null>");

        // Free the old preview if any
        if (previewItem)
        {
            ac_free_item(previewItem);
        }

        // Copy first item into a standalone allocation for preview
        previewItem = ac_get_item(ankiCtx, items[0].local_id);
        ac_free_items(items, outCount);

        if (previewItem)
        {
            LOG_DEBUG("[AnkiDeck] ac_get_item OK for local_id, deck=\"{}\"\n",
                      previewItem->deck ? previewItem->deck : "<null>");
        }
        else
        {
            LOG_DEBUG("[AnkiDeck] ac_get_item returned null for local_id={}\n", items[0].local_id);
        }

        previewDeck = deckName;
        showCardPreview = true;
    }
    else
    {
        LOG_DEBUG("[AnkiDeck] NO CARDS FOUND for deck \"{}\" — outCount={}, items={}\n", deckName, outCount,
                  (items ? "non-null" : "null"));
        statusMsg = "No cards found in \"" + deckName + "\".";
        showCardPreview = false;
    }
}

void drawCardPreviewPopup()
{
    if (!showCardPreview || !previewItem)
    {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(480, 320), ImGuiCond_FirstUseEver);
    bool open = showCardPreview;
    if (ImGui::Begin("Card Preview", &open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::TextColored(ImVec4(0.4f, 0.7f, 1.0f, 1.0f), "Deck: %s", previewDeck.c_str());
        ImGui::Separator();
        ImGui::Spacing();

        // Surface (large)
        const char *surface = previewItem->surface ? previewItem->surface : "";
        ImHtml::renderHtml(surface, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), 1.4f);

        ImGui::Spacing();

        // Reading
        if (previewItem->reading && previewItem->reading[0] != '\0')
        {
            ImGui::TextColored(ImVec4(0.7f, 0.9f, 0.7f, 1.0f), "Reading:");
            ImGui::SameLine();
            ImHtml::renderHtml(previewItem->reading, ImVec4(0.7f, 0.9f, 0.7f, 1.0f));
        }

        // Meaning
        if (previewItem->meaning && previewItem->meaning[0] != '\0')
        {
            ImGui::TextColored(ImVec4(0.9f, 0.8f, 0.5f, 1.0f), "Meaning:");
            ImGui::SameLine();
            ImHtml::renderHtml(previewItem->meaning, ImVec4(0.9f, 0.8f, 0.5f, 1.0f));
        }

        // Example sentences
        if (previewItem->example_ja && previewItem->example_ja[0] != '\0')
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.9f, 1.0f), "例文:");
            ImHtml::renderHtml(previewItem->example_ja, ImVec4(0.6f, 0.6f, 0.9f, 1.0f));
            if (previewItem->example_en && previewItem->example_en[0] != '\0')
            {
                ImHtml::renderHtml(previewItem->example_en, ImVec4(0.75f, 0.75f, 0.85f, 1.0f));
            }
        }

        // Tags
        if (previewItem->tags && previewItem->tags[0] != '\0')
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "Tags: %s", previewItem->tags);
        }

        // JLPT
        if (previewItem->jlpt_level && previewItem->jlpt_level[0] != '\0')
        {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "[%s]", previewItem->jlpt_level);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button("Close##CardPreview", ImVec2(100, 0)))
        {
            showCardPreview = false;
        }
        ImGui::SetWindowFontScale(1.0f);
    }
    ImGui::End();

    if (!open)
    {
        showCardPreview = false;
    }
}

} // anonymous namespace

void drawKaiwa_ankiDeckWindow()
{
    if (!initialized)
    {
        initAnki();
        initialized = true;
    }

    // Window setup — same pattern as settings_window
    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
        glfwRestoreWindow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }

    centerWindowOnCursorMonitor(overlayWindow, 700, 520);
    glfwSetWindowOpacity(overlayWindow, 0.92f);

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
    glClearColor(0.15f, 0.15f, 0.18f, 1.0f);
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kInnerFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    ImGui::Begin("KaiwaLens", nullptr, kInnerFlags);

    if (ImGui::BeginChild("AnkiDeckBrowserContent", ImGui::GetContentRegionAvail(), false, ImGuiWindowFlags_None))
    {
        ImGui::TextUnformatted("Anki Deck Browser");
        ImGui::Separator();
        ImGui::Spacing();

        // Connection status
        if (connectionOk)
        {
            ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "%s", statusMsg.c_str());
        }
        else
        {
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", statusMsg.c_str());
        }

        ImGui::Spacing();

        // Toolbar
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button("Refresh"))
        {
            if (connectionOk)
            {
                refreshDecks();
            }
            else
            {
                // Retry connection
                cleanup();
                initAnki();
                initialized = true;
            }
        }
        ImGui::SameLine();

        // "Preview Card" button — enabled when exactly 1 deck selected
        int selectedCount = 0;
        int lastSelected = -1;
        for (size_t i = 0; i < deckSelected.size(); ++i)
        {
            if (deckSelected[i])
            {
                selectedCount++;
                lastSelected = static_cast<int>(i);
            }
        }

        bool canPreview = (selectedCount == 1) && connectionOk;
        if (!canPreview)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("Preview Card"))
        {
            if (lastSelected >= 0)
            {
                loadPreviewCard(deckNames[lastSelected]);
            }
        }
        if (!canPreview)
        {
            ImGui::EndDisabled();
        }
        ImGui::SetWindowFontScale(1.0f);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Deck list with checkboxes
        if (deckNames.empty() && connectionOk)
        {
            ImGui::TextUnformatted("No decks available.");
        }
        else if (!deckNames.empty())
        {
            if (ImGui::BeginTable("AnkiDecksTable", 2,
                                  ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                  ImVec2(0, ImGui::GetContentRegionAvail().y - 40)))
            {
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 40.0f);
                ImGui::TableSetupColumn("Deck Name");
                ImGui::TableHeadersRow();

                for (size_t i = 0; i < deckNames.size(); ++i)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::PushID(static_cast<int>(i));
                    bool sel = deckSelected[i];
                    if (ImGui::Checkbox("##sel", &sel))
                    {
                        deckSelected[i] = sel;
                    }
                    ImGui::PopID();

                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(deckNames[i].c_str());
                }
                ImGui::EndTable();
            }
        }

        // Bottom bar
        ImGui::Spacing();
        if (selectedCount > 0)
        {
            ImGui::Text("%d deck(s) selected", selectedCount);
            ImGui::SameLine();
        }
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button("Close"))
        {
            cleanup();
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            glfwSetWindowOpacity(overlayWindow, 0.0f);
        }
        ImGui::SetWindowFontScale(1.0f);
    }
    ImGui::EndChild();

    // Draw the card preview as a secondary ImGui window overlaid on top
    drawCardPreviewPopup();

    ImGui::End();
    ImGui::Render();

    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
