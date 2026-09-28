#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <string>
#include <vector>
#include <cstdint>

#include "kaiwa_app.hpp"
#include "kaiwa_theme.hpp"
#include "ui_text.hpp"
#include "imgui_html.hpp"
#include <nihongo/anki/ankiconnect_api.h>
#include "logger/log.hpp"
#include <settings/manager.hpp>
#include <filesystem>

#include "metrics/profiler.hpp"
#include "window_show.hpp"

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
/// The status line as a phrase key and its values, put together when drawn
/// so it follows a change of language (spec 024). Empty key: no line.
static std::string statusKey;
static long long statusCount = 0;
static std::string statusValue; ///< the version, or the deck's name

namespace ui = KaiwaUI::Text;

std::string statusLine()
{
    // plural() fills a plain phrase too: one call for every status.
    return statusKey.empty() ? std::string()
                             : ui::plural(statusKey, statusCount, {{"version", statusValue}, {"deck", statusValue}});
}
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
    statusKey.clear();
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
        deckNames.reserve(static_cast<std::size_t>(count));
        deckSelected.resize(static_cast<std::size_t>(count), false);
        for (int i = 0; i < count; ++i)
        {
            deckNames.emplace_back(names[i]);
            LOG_DEBUG("[AnkiDeck]   deck[{}]: \"{}\"\n", i, names[i]);
        }
        ac_free_strings(names, count);
        statusKey = ui::key("anki.status.loaded");
        statusCount = count;
    }
    else if (count == 0)
    {
        statusKey = ui::key("anki.status.no_decks");
    }
    else
    {
        LOG_DEBUG("[AnkiDeck] refreshDecks: FAILED (count={})\n", count);
        statusKey = ui::key("anki.status.fetch_failed");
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
        statusKey = ui::key("anki.status.no_context");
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
        statusKey = ui::key("anki.status.connected");
        statusValue = std::to_string(ver);
        refreshDecks();
    }
    else
    {
        connectionOk = false;
        LOG_DEBUG("[AnkiDeck] initAnki: NOT connected\n");
        statusKey = ui::key("anki.status.disconnected");
    }
}

/// A preview loads in steps: one AnkiConnect query per step, sent from
/// here and read back by pumpPreviewLoad once per frame. It used to spin on
/// ac_is_busy inside the frame - a full core and a frozen window for up to
/// four queries of a 5 s timeout each when Anki was closed (#389).
struct PreviewLoad
{
    bool running = false;
    std::string deck;
    std::vector<std::string> queries;
    size_t next = 0; ///< the query to send next
};
static PreviewLoad g_preview;

static void finishPreviewLoad();

/// Sends the next query AnkiConnect accepts; with none left, finishes.
static void advancePreviewQuery()
{
    while (g_preview.next < g_preview.queries.size())
    {
        const std::string &query = g_preview.queries[g_preview.next++];
        LOG_DEBUG("[AnkiDeck] ac_import_due attempt {}/{}: query=\"{}\"\n", g_preview.next, g_preview.queries.size(),
                  query);
        const AcErrorCode err = ac_import_due(ankiCtx, query.c_str(), 1);
        if (err == AC_OK)
        {
            return; // in flight; pumpPreviewLoad reads the result
        }
        LOG_DEBUG("[AnkiDeck] ac_import_due FAILED: err={}\n", static_cast<int>(err));
    }
    finishPreviewLoad();
}

void loadPreviewCard(const std::string &deckName)
{
    if (!ankiCtx)
    {
        LOG_DEBUG("[AnkiDeck] loadPreviewCard: ankiCtx is null, aborting\n");
        return;
    }
    if (g_preview.running)
    {
        return;
    }

    LOG_DEBUG("[AnkiDeck] loadPreviewCard: deck=\"{}\"\n", deckName);

    // Check how many items are already in local DB for this deck
    int localCount = ac_get_item_count(ankiCtx, deckName.c_str());
    LOG_DEBUG("[AnkiDeck] local item count for deck \"{}\": {}\n", deckName, localCount);

    // Import one card from that deck to have local data
    // Try multiple query strategies — AnkiConnect findNotes can be picky
    // about deck name quoting when names contain spaces or special chars
    g_preview.running = true;
    g_preview.deck = deckName;
    g_preview.queries = {
        "deck:\"" + deckName + "\"",        // deck:"Name"  (standard)
        "\"deck:" + deckName + "\"",        // "deck:Name"  (full-phrase)
        "deck:\"" + deckName + "\" card:1", // with card:1 filter
        "deck:\"" + deckName + "*\"",       // wildcard for sub-decks
    };
    g_preview.next = 0;
    advancePreviewQuery();
}

/// Once per frame: when the query in flight has finished, takes its result
/// and either finishes the preview or sends the next query.
static void pumpPreviewLoad()
{
    if (!g_preview.running || !ankiCtx || ac_is_busy(ankiCtx))
    {
        return;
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
        LOG_DEBUG("[AnkiDeck] query #{} succeeded with {} item(s)\n", g_preview.next, lastResult.count);
        finishPreviewLoad();
    }
    else
    {
        LOG_DEBUG("[AnkiDeck] query #{} returned 0 items, trying next...\n", g_preview.next);
        advancePreviewQuery();
    }
}

/// The queries are over: show what the local table now holds for the deck.
static void finishPreviewLoad()
{
    g_preview.running = false;
    const std::string &deckName = g_preview.deck;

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
        statusKey = ui::key("anki.status.no_cards");
        statusValue = deckName;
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
    if (ImGui::Begin(ui::label("anki.preview.title", "KaiwaLensCardPreview"), &open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::TextColored(kaiwaTheme().accentText, "%s",
                           ui::fill("anki.preview.deck", {{"deck", previewDeck}}).c_str());
        ImGui::Separator();
        ImGui::Spacing();

        // Surface (large)
        const char *surface = previewItem->surface ? previewItem->surface : "";
        ImHtml::renderHtml(surface, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), 1.4f);

        ImGui::Spacing();

        // Reading
        if (previewItem->reading && previewItem->reading[0] != '\0')
        {
            ImGui::TextColored(kaiwaTheme().accentText, "%s", ui::tr("anki.preview.reading"));
            ImGui::SameLine();
            ImHtml::renderHtml(previewItem->reading, kaiwaTheme().success);
        }

        // Meaning
        if (previewItem->meaning && previewItem->meaning[0] != '\0')
        {
            ImGui::TextColored(kaiwaTheme().accentText, "%s", ui::tr("anki.preview.meaning"));
            ImGui::SameLine();
            ImHtml::renderHtml(previewItem->meaning, kaiwaTheme().ink);
        }

        // Example sentences
        if (previewItem->example_ja && previewItem->example_ja[0] != '\0')
        {
            ImGui::Spacing();
            ImGui::TextColored(kaiwaTheme().inkSoft, "%s", ui::tr("anki.preview.examples"));
            ImHtml::renderHtml(previewItem->example_ja, kaiwaTheme().ink);
            if (previewItem->example_en && previewItem->example_en[0] != '\0')
            {
                ImHtml::renderHtml(previewItem->example_en, kaiwaTheme().inkSoft);
            }
        }

        // Tags
        if (previewItem->tags && previewItem->tags[0] != '\0')
        {
            ImGui::Spacing();
            ImGui::TextColored(kaiwaTheme().inkSoft, "%s",
                               ui::fill("anki.preview.tags", {{"tags", previewItem->tags}}).c_str());
        }

        // JLPT
        if (previewItem->jlpt_level && previewItem->jlpt_level[0] != '\0')
        {
            ImGui::SameLine();
            ImGui::TextColored(kaiwaTheme().inkSoft, "%s",
                               ui::fill("anki.preview.jlpt", {{"level", previewItem->jlpt_level}}).c_str());
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::SetWindowFontScale(0.5f);
        if (kaiwaButton(ui::label("anki.preview.close"), ImVec2(100, 0)))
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
    RECORD_CALL();
    pumpPreviewLoad();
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
        restoreAndShow(overlayWindow);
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

    kaiwaClearToGround();
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kInnerFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    // UI-IMGUI-005: its own id — see settings_window.cc for what the three
    // screens sharing Begin("KaiwaLens") were sharing.
    ImGui::Begin(ui::label("anki.title", "KaiwaLensAnkiDecks"), nullptr, kInnerFlags);

    if (ImGui::BeginChild("AnkiDeckBrowserContent", ImGui::GetContentRegionAvail(), ImGuiChildFlags_None,
                          ImGuiWindowFlags_None))
    {
        ImGui::TextUnformatted(ui::tr("anki.heading"));
        ImGui::Separator();
        ImGui::Spacing();

        // Connection status
        if (connectionOk)
        {
            kaiwaStatusText(KaiwaStatus::Success, statusLine());
        }
        else
        {
            kaiwaStatusText(KaiwaStatus::Danger, statusLine());
        }

        ImGui::Spacing();

        // Toolbar
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button(ui::label("anki.refresh")))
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

        bool canPreview = (selectedCount == 1) && connectionOk && !g_preview.running;
        if (!canPreview)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button(ui::label("anki.preview_card")))
        {
            if (lastSelected >= 0)
            {
                loadPreviewCard(deckNames[static_cast<std::size_t>(lastSelected)]);
            }
        }
        if (!canPreview)
        {
            ImGui::EndDisabled();
        }
        if (g_preview.running)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", ui::tr("anki.preview.loading"));
        }
        ImGui::SetWindowFontScale(1.0f);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Deck list with checkboxes
        if (deckNames.empty() && connectionOk)
        {
            ImGui::TextUnformatted(ui::tr("anki.no_decks"));
        }
        else if (!deckNames.empty())
        {
            if (ImGui::BeginTable("AnkiDecksTable", 2,
                                  ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                  ImVec2(0, ImGui::GetContentRegionAvail().y - 40)))
            {
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 40.0f);
                ImGui::TableSetupColumn(ui::tr("anki.column.deck"));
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
            ImGui::TextUnformatted(ui::plural("anki.selected", selectedCount).c_str());
            ImGui::SameLine();
        }
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button(ui::label("anki.close")))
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
}
