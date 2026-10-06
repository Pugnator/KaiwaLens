#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <cstdint>

#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"
#include "imgui_html.hh"
#include <nihongo/anki/ankiconnect_api.h>
#include "logger/log.hpp"
#include <settings/manager.hh>
#include <filesystem>

#include "metrics/profiler.hh"
#include "window_show.hh"

using enum AcErrorCode;
using enum AcStatus;
using enum AcLogLevel;

namespace
{
namespace ui = KaiwaUI::Text;
using KaiwaUI::Tasks::Lane;

// ─── The Network lane's state ───
//
// The AnkiConnect handle, and everything asked of it, belong to the Network
// lane (ui_tasks.hh). Opening it reads SQLite; the connection check and the
// deck list wait on Anki over HTTP, out to the 5 s timeout when Anki is
// closed; the preview reads the local table. All of it ran in the frame
// until 2026-10-06. A lane is one thread, so the handle is never used from
// two at once, and closing it there cannot pull it from under a query.
namespace lane
{
AcHandle ankiCtx = nullptr;

/// A preview loads in steps: one AnkiConnect query per step, sent here and
/// read back by pollPreview each time the frame asks. It used to spin on
/// ac_is_busy inside the frame - a full core and a frozen window for up to
/// four queries of a 5 s timeout each when Anki was closed (#389).
struct PreviewLoad
{
    bool running = false;
    std::string deck;
    std::vector<std::string> queries;
    size_t next = 0; ///< the query to send next
};
PreviewLoad preview;
} // namespace lane

// ─── What the lane sends back ───

/// Anki's deck list; count is -1 when the request failed.
struct DeckList
{
    int32_t count = -1;
    std::vector<std::string> names;
};

/// What opening the handle and asking for Anki found.
struct Connection
{
    bool context = false; ///< the handle opened
    bool connected = false;
    int32_t version = 0;
    DeckList decks;
};

/// The previewed card, copied out of the library's allocation so the frame
/// draws from strings it owns.
struct PreviewCard
{
    std::string surface;
    std::string reading;
    std::string meaning;
    std::string exampleJa;
    std::string exampleEn;
    std::string tags;
    std::string jlptLevel;
};

/// A poll of the preview load: not done while a query is in flight.
struct PreviewAnswer
{
    bool done = false;
    std::string deck;
    std::optional<PreviewCard> card;
};

// ─── The UI thread's state ───
static bool initialized = false;
static std::vector<std::string> deckNames;
static std::vector<bool> deckSelected;
/// The status line as a phrase key and its values, put together when drawn
/// so it follows a change of language (spec 024). Empty key: no line.
static std::string statusKey;
static int64_t statusCount = 0;
static std::string statusValue; ///< the version, or the deck's name

std::string statusLine()
{
    // plural() fills a plain phrase too: one call for every status.
    return statusKey.empty() ? std::string()
                             : ui::plural(statusKey, statusCount, {{"version", statusValue}, {"deck", statusValue}});
}
static bool connectionOk = false;
/// A connection check or a deck list is on its way back from the lane.
static bool talking = false;
/// Counts the window's openings: an answer meant for one since closed is
/// dropped rather than drawn into the next.
static uint32_t session = 0;

// Card preview state
static bool showCardPreview = false;
static std::optional<PreviewCard> previewCard;
static std::string previewDeck;
static bool previewRunning = false;   ///< the lane is loading a preview
static bool previewPollAsked = false; ///< a poll is queued on the lane

// ─── On the Network lane ───

// Log callback: forward library logs to app logger
void ankiLogCallback(int32_t level, const char *message, void * /*user_data*/)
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

/// On the lane: Anki's deck names, over HTTP.
DeckList fetchDecks()
{
    DeckList out;
    if (!lane::ankiCtx)
    {
        LOG_DEBUG("[AnkiDeck] fetchDecks: ankiCtx is null\n");
        return out;
    }

    char **names = nullptr;
    out.count = ac_get_deck_names(lane::ankiCtx, &names);
    LOG_DEBUG("[AnkiDeck] fetchDecks: ac_get_deck_names returned count={}\n", out.count);
    if (out.count > 0)
    {
        out.names.reserve(static_cast<std::size_t>(out.count));
        for (int32_t i = 0; i < out.count; ++i)
        {
            out.names.emplace_back(names[i]);
            LOG_DEBUG("[AnkiDeck]   deck[{}]: \"{}\"\n", i, names[i]);
        }
        ac_free_strings(names, out.count);
    }
    else if (out.count < 0)
    {
        LOG_DEBUG("[AnkiDeck] fetchDecks: FAILED (count={})\n", out.count);
    }
    return out;
}

/// On the lane: opens the handle if it is not open, then asks for Anki.
/// A retry reuses the handle; only the HTTP half can have changed.
Connection connectAnki()
{
    Connection out;
    if (!lane::ankiCtx)
    {
        LOG_DEBUG("[AnkiDeck] connectAnki: creating context...\n");
        auto ankiDbPath =
            (std::filesystem::path(Settings::getMainDatabasePath()).parent_path() / "ankiconnect.db3").string();
        LOG_DEBUG("[AnkiDeck] connectAnki: DB path={}\n", ankiDbPath);
        lane::ankiCtx = ac_create(ankiDbPath.c_str());
        if (!lane::ankiCtx)
        {
            LOG_DEBUG("[AnkiDeck] connectAnki: ac_create FAILED\n");
            return out;
        }
        // Wire log callback so importer/worker logs appear in log.txt
        ac_set_log_callback(lane::ankiCtx, ankiLogCallback, nullptr);
    }
    out.context = true;

    LOG_DEBUG("[AnkiDeck] connectAnki: checking connection...\n");
    AcStatus st = ac_check_connection(lane::ankiCtx);
    LOG_DEBUG("[AnkiDeck] connectAnki: ac_check_connection returned {}\n", static_cast<int32_t>(st));
    if (st == AC_STATUS_CONNECTED)
    {
        out.connected = true;
        out.version = ac_get_version(lane::ankiCtx);
        LOG_DEBUG("[AnkiDeck] connectAnki: connected, version={}\n", out.version);
        out.decks = fetchDecks();
    }
    else
    {
        LOG_DEBUG("[AnkiDeck] connectAnki: NOT connected\n");
    }
    return out;
}

/// On the lane: closes the handle. ac_destroy cancels an import in flight
/// and joins the library's worker, which may wait out a request.
void disconnectAnki()
{
    lane::preview = {};
    if (lane::ankiCtx)
    {
        ac_destroy(lane::ankiCtx);
        lane::ankiCtx = nullptr;
    }
}

/// On the lane: the queries are over; what the local table now holds for
/// the deck.
PreviewAnswer finishPreviewLoad()
{
    lane::preview.running = false;
    PreviewAnswer answer;
    answer.done = true;
    answer.deck = lane::preview.deck;
    const std::string &deckName = answer.deck;
    if (!lane::ankiCtx)
    {
        return answer;
    }

    // Recheck local count after import attempts
    int32_t afterCount = ac_get_item_count(lane::ankiCtx, deckName.c_str());
    LOG_DEBUG("[AnkiDeck] local item count after import: {}\n", afterCount);

    // Also check with no filter to see total items
    int32_t totalAll = ac_get_item_count(lane::ankiCtx, nullptr);
    LOG_DEBUG("[AnkiDeck] total local items (all decks): {}\n", totalAll);

    // Now try getting the first session item filtered by the deck we just imported
    AcSessionConfig cfg{};
    cfg.seed = 1;
    cfg.limit = 1;
    cfg.deck_filter = deckName.c_str();
    cfg.tag_filter = nullptr;

    LOG_DEBUG("[AnkiDeck] ac_get_session_items: seed={}, limit={}, deck_filter=\"{}\"\n", cfg.seed, cfg.limit,
              deckName);

    int32_t outCount = 0;
    AcStudyItem *items = ac_get_session_items(lane::ankiCtx, &cfg, &outCount);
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
        int32_t allCount = 0;
        AcStudyItem *allItems = ac_get_session_items(lane::ankiCtx, &cfgAll, &allCount);
        if (allItems && allCount > 0)
        {
            LOG_DEBUG("[AnkiDeck] unfiltered query returned {} items. Dumping stored deck names:\n", allCount);
            for (int32_t di = 0; di < allCount; ++di)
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

    if (!items || outCount == 0)
    {
        LOG_DEBUG("[AnkiDeck] NO CARDS FOUND for deck \"{}\" — outCount={}, items={}\n", deckName, outCount,
                  (items ? "non-null" : "null"));
        return answer;
    }

    LOG_DEBUG("[AnkiDeck] preview item[0]: local_id={}, surface=\"{}\", deck=\"{}\", reading=\"{}\"\n",
              items[0].local_id, items[0].surface ? items[0].surface : "<null>",
              items[0].deck ? items[0].deck : "<null>", items[0].reading ? items[0].reading : "<null>");

    const int64_t localId = items[0].local_id;
    ac_free_items(items, outCount);
    AcStudyItem *item = ac_get_item(lane::ankiCtx, localId);
    if (!item)
    {
        LOG_DEBUG("[AnkiDeck] ac_get_item returned null for local_id={}\n", localId);
        return answer;
    }
    LOG_DEBUG("[AnkiDeck] ac_get_item OK for local_id, deck=\"{}\"\n", item->deck ? item->deck : "<null>");

    auto text = [](const char *s) { return s ? std::string(s) : std::string(); };
    answer.card =
        PreviewCard{text(item->surface),    text(item->reading), text(item->meaning),   text(item->example_ja),
                    text(item->example_en), text(item->tags),    text(item->jlpt_level)};
    ac_free_item(item);
    return answer;
}

/// On the lane: sends the next query AnkiConnect accepts; with none left,
/// finishes. Not done while a query is in flight.
PreviewAnswer advancePreviewQuery()
{
    while (lane::ankiCtx && lane::preview.next < lane::preview.queries.size())
    {
        const std::string &query = lane::preview.queries[lane::preview.next++];
        LOG_DEBUG("[AnkiDeck] ac_import_due attempt {}/{}: query=\"{}\"\n", lane::preview.next,
                  lane::preview.queries.size(), query);
        const AcErrorCode err = ac_import_due(lane::ankiCtx, query.c_str(), 1);
        if (err == AC_OK)
        {
            return {}; // in flight; pollPreview reads the result
        }
        LOG_DEBUG("[AnkiDeck] ac_import_due FAILED: err={}\n", static_cast<int32_t>(err));
    }
    return finishPreviewLoad();
}

/// On the lane: starts a preview of @p deckName.
PreviewAnswer startPreviewLoad(const std::string &deckName)
{
    LOG_DEBUG("[AnkiDeck] loadPreviewCard: deck=\"{}\"\n", deckName);
    lane::preview = {};
    lane::preview.running = true;
    lane::preview.deck = deckName;
    if (!lane::ankiCtx)
    {
        LOG_DEBUG("[AnkiDeck] loadPreviewCard: ankiCtx is null, aborting\n");
        return finishPreviewLoad();
    }

    // Check how many items are already in local DB for this deck
    int32_t localCount = ac_get_item_count(lane::ankiCtx, deckName.c_str());
    LOG_DEBUG("[AnkiDeck] local item count for deck \"{}\": {}\n", deckName, localCount);

    // Import one card from that deck to have local data
    // Try multiple query strategies — AnkiConnect findNotes can be picky
    // about deck name quoting when names contain spaces or special chars
    lane::preview.queries = {
        "deck:\"" + deckName + "\"",        // deck:"Name"  (standard)
        "\"deck:" + deckName + "\"",        // "deck:Name"  (full-phrase)
        "deck:\"" + deckName + "\" card:1", // with card:1 filter
        "deck:\"" + deckName + "*\"",       // wildcard for sub-decks
    };
    return advancePreviewQuery();
}

/// On the lane: when the query in flight has finished, takes its result and
/// either finishes the preview or sends the next query.
PreviewAnswer pollPreview()
{
    if (!lane::preview.running || !lane::ankiCtx)
    {
        return finishPreviewLoad();
    }
    if (ac_is_busy(lane::ankiCtx))
    {
        return {};
    }
    AcResult lastResult = ac_get_last_result(lane::ankiCtx);
    const char *lastErr = ac_get_last_error(lane::ankiCtx);
    LOG_DEBUG("[AnkiDeck] import done. last_result: error_code={}, count={}, note_id={}\n",
              static_cast<int32_t>(lastResult.error_code), lastResult.count, lastResult.note_id);
    if (lastErr && lastErr[0])
    {
        LOG_DEBUG("[AnkiDeck] last_error: \"{}\"\n", lastErr);
    }
    if (lastResult.count > 0)
    {
        LOG_DEBUG("[AnkiDeck] query #{} succeeded with {} item(s)\n", lane::preview.next, lastResult.count);
        return finishPreviewLoad();
    }
    LOG_DEBUG("[AnkiDeck] query #{} returned 0 items, trying next...\n", lane::preview.next);
    return advancePreviewQuery();
}

// ─── On the UI thread ───

void applyDecks(const DeckList &decks)
{
    deckNames = decks.names;
    deckSelected.assign(deckNames.size(), false);
    if (decks.count > 0)
    {
        statusKey = ui::key("anki.status.loaded");
        statusCount = decks.count;
    }
    else if (decks.count == 0)
    {
        statusKey = ui::key("anki.status.no_decks");
    }
    else
    {
        statusKey = ui::key("anki.status.fetch_failed");
    }
}

/// Opens the handle if need be and asks for Anki, on the lane; the status
/// says so until the answer is back.
void connect()
{
    talking = true;
    connectionOk = false;
    statusKey = ui::key("anki.status.connecting");
    const uint32_t asked = session;
    KaiwaUI::Tasks::run(
        [asked]
        {
            auto found = std::make_shared<Connection>(connectAnki());
            KaiwaUI::Tasks::post(
                [found, asked]
                {
                    if (asked != session)
                    {
                        return;
                    }
                    talking = false;
                    connectionOk = found->connected;
                    if (!found->context)
                    {
                        statusKey = ui::key("anki.status.no_context");
                    }
                    else if (!found->connected)
                    {
                        statusKey = ui::key("anki.status.disconnected");
                    }
                    else
                    {
                        statusKey = ui::key("anki.status.connected");
                        statusValue = std::to_string(found->version);
                        applyDecks(found->decks);
                    }
                });
        },
        Lane::Network);
}

/// Asks Anki for its decks again, on the lane.
void refreshDecks()
{
    talking = true;
    statusKey = ui::key("anki.status.refreshing");
    const uint32_t asked = session;
    KaiwaUI::Tasks::run(
        [asked]
        {
            auto decks = std::make_shared<DeckList>(fetchDecks());
            KaiwaUI::Tasks::post(
                [decks, asked]
                {
                    if (asked != session)
                    {
                        return;
                    }
                    talking = false;
                    applyDecks(*decks);
                });
        },
        Lane::Network);
}

/// Shows what a finished preview load found.
void applyPreview(const PreviewAnswer &answer)
{
    previewRunning = false;
    if (answer.card)
    {
        previewCard = answer.card;
        previewDeck = answer.deck;
        showCardPreview = true;
    }
    else
    {
        statusKey = ui::key("anki.status.no_cards");
        statusValue = answer.deck;
        showCardPreview = false;
    }
}

/// Takes a preview answer from the lane, unless the window closed since.
void postPreview(PreviewAnswer answer, uint32_t asked)
{
    auto shared = std::make_shared<PreviewAnswer>(std::move(answer));
    KaiwaUI::Tasks::post(
        [shared, asked]
        {
            if (asked != session)
            {
                return;
            }
            previewPollAsked = false;
            if (shared->done)
            {
                applyPreview(*shared);
            }
        });
}

void loadPreviewCard(const std::string &deckName)
{
    if (previewRunning)
    {
        return;
    }
    previewRunning = true;
    previewPollAsked = true; // until the first answer: the lane is sending
    const uint32_t asked = session;
    KaiwaUI::Tasks::run([deckName, asked] { postPreview(startPreviewLoad(deckName), asked); }, Lane::Network);
}

/// Once per frame: while a preview loads and no poll is queued, asks the
/// lane whether the query in flight has finished. The frame never waits.
void pumpPreviewLoad()
{
    if (!previewRunning || previewPollAsked)
    {
        return;
    }
    previewPollAsked = true;
    const uint32_t asked = session;
    KaiwaUI::Tasks::run([asked] { postPreview(pollPreview(), asked); }, Lane::Network);
}

void cleanup()
{
    // Answers still on their way belong to the session being closed.
    ++session;
    KaiwaUI::Tasks::run(disconnectAnki, Lane::Network);
    previewCard.reset();
    previewRunning = false;
    previewPollAsked = false;
    deckNames.clear();
    deckSelected.clear();
    initialized = false;
    showCardPreview = false;
    connectionOk = false;
    talking = false;
    statusKey.clear();
}

void drawCardPreviewPopup()
{
    if (!showCardPreview || !previewCard)
    {
        return;
    }
    const PreviewCard &card = *previewCard;

    ImGui::SetNextWindowSize(ImVec2(480, 320), ImGuiCond_FirstUseEver);
    bool open = showCardPreview;
    if (ImGui::Begin(ui::label("anki.preview.title", "KaiwaLensCardPreview"), &open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::TextColored(kaiwaTheme().accentText, "%s",
                           ui::fill("anki.preview.deck", {{"deck", previewDeck}}).c_str());
        ImGui::Separator();
        ImGui::Spacing();

        // Surface (large)
        ImHtml::renderHtml(card.surface.c_str(), ImVec4(1.0f, 1.0f, 1.0f, 1.0f), 1.4f);

        ImGui::Spacing();

        // Reading
        if (!card.reading.empty())
        {
            ImGui::TextColored(kaiwaTheme().accentText, "%s", ui::tr("anki.preview.reading"));
            ImGui::SameLine();
            ImHtml::renderHtml(card.reading.c_str(), kaiwaTheme().success);
        }

        // Meaning
        if (!card.meaning.empty())
        {
            ImGui::TextColored(kaiwaTheme().accentText, "%s", ui::tr("anki.preview.meaning"));
            ImGui::SameLine();
            ImHtml::renderHtml(card.meaning.c_str(), kaiwaTheme().ink);
        }

        // Example sentences
        if (!card.exampleJa.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(kaiwaTheme().inkSoft, "%s", ui::tr("anki.preview.examples"));
            ImHtml::renderHtml(card.exampleJa.c_str(), kaiwaTheme().ink);
            if (!card.exampleEn.empty())
            {
                ImHtml::renderHtml(card.exampleEn.c_str(), kaiwaTheme().inkSoft);
            }
        }

        // Tags
        if (!card.tags.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(kaiwaTheme().inkSoft, "%s",
                               ui::fill("anki.preview.tags", {{"tags", card.tags}}).c_str());
        }

        // JLPT
        if (!card.jlptLevel.empty())
        {
            ImGui::SameLine();
            ImGui::TextColored(kaiwaTheme().inkSoft, "%s",
                               ui::fill("anki.preview.jlpt", {{"level", card.jlptLevel}}).c_str());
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
        connect();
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

        // Connection status; while Anki is being asked, neither good nor bad.
        if (talking)
        {
            ImGui::TextDisabled("%s", statusLine().c_str());
        }
        else if (connectionOk)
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
        if (talking)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button(ui::label("anki.refresh")))
        {
            if (connectionOk)
            {
                refreshDecks();
            }
            else
            {
                // Retry connection
                connect();
            }
        }
        if (talking)
        {
            ImGui::EndDisabled();
        }
        ImGui::SameLine();

        // "Preview Card" button — enabled when exactly 1 deck selected
        int32_t selectedCount = 0;
        int32_t lastSelected = -1;
        for (size_t i = 0; i < deckSelected.size(); ++i)
        {
            if (deckSelected[i])
            {
                selectedCount++;
                lastSelected = static_cast<int32_t>(i);
            }
        }

        bool canPreview = (selectedCount == 1) && connectionOk && !talking && !previewRunning;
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
        if (previewRunning)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", ui::tr("anki.preview.loading"));
        }
        ImGui::SetWindowFontScale(1.0f);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Deck list with checkboxes
        if (deckNames.empty() && connectionOk && !talking)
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
                    ImGui::PushID(static_cast<int32_t>(i));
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
