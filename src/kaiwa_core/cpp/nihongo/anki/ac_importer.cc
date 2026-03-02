/**
 * @file ac_importer.cc
 * @brief Import pipeline implementation.
 */

#include "ac_importer.hpp"
#include "ac_context.hpp"
#include "ac_http.hpp"
#include "settings/manager.hpp"
#include <algorithm>
#include <sstream>

namespace Anki
{

    namespace
    {
        // Extract deck name from query string (e.g. deck:"Japanese" -> "Japanese").
        std::string extractDeckNameFromQuery(const std::string &query)
        {
            auto pos = query.find("deck:");
            if (pos == std::string::npos)
                return "";

            size_t nameStart = pos + 5; // length of "deck:"
            if (nameStart < query.size() && query[nameStart] == '"')
            {
                ++nameStart;
                auto nameEnd = query.find('"', nameStart);
                if (nameEnd != std::string::npos)
                    return query.substr(nameStart, nameEnd - nameStart);
                return "";
            }

            auto nameEnd = query.find(' ', nameStart);
            return query.substr(nameStart,
                                nameEnd == std::string::npos ? std::string::npos : nameEnd - nameStart);
        }

        // Augment query with deck/tag filters from settings.
        std::string augmentQueryFromSettings(const std::string &baseQuery)
        {
            auto ankiSettings = Settings::SettingsManager::get().getAnkiSettings();
            std::string result = baseQuery;
            if (!ankiSettings.game.sourceDeck.empty())
                result = "\"deck:" + ankiSettings.game.sourceDeck + "\" " + result;
            if (!ankiSettings.game.sourceTag.empty())
                result += " \"tag:" + ankiSettings.game.sourceTag + "\"";
            return result;
        }

        // Try wildcard variant of deck query when original returns 0 results.
        std::vector<int64_t> retryFindNotesWithWildcard(
            AcContext &ctx, const std::string &baseQuery,
            const int *backoff, int retries)
        {
            std::string wildcardQuery = baseQuery;
            auto dqPos = wildcardQuery.find("deck:");
            if (dqPos == std::string::npos)
                return {};

            size_t valStart = dqPos + 5;
            if (valStart < wildcardQuery.size() && wildcardQuery[valStart] == '"')
            {
                auto closing = wildcardQuery.find('"', valStart + 1);
                if (closing != std::string::npos)
                    wildcardQuery.insert(closing, "*");
            }

            ctx.worker().log(AC_LOG_INFO, "Retrying with wildcard query: \"" + wildcardQuery + "\"");
            std::string findReq = buildFindNotesRequest(wildcardQuery);
            ctx.worker().log(AC_LOG_DEBUG, "findNotes retry request body: " + findReq);
            auto httpRes = httpPostJsonWithRetry(ctx.url(), findReq, ctx.timeoutMs(), retries, backoff);
            if (!httpRes.ok())
                return {};

            ctx.worker().log(AC_LOG_DEBUG, "findNotes retry response body: " + httpRes.body);
            auto noteIds = parseFindNotesResponse(httpRes.body);
            ctx.worker().log(AC_LOG_INFO, "Wildcard retry found " + std::to_string(noteIds.size()) + " note IDs");
            return noteIds;
        }

        // Fetch real deck names via cardsInfo for a chunk of notes.
        void fetchDeckMappings(AcContext &ctx, const std::vector<AnkiNoteInfo> &notes,
                               size_t chunkIndex, const int *backoff, int retries,
                               std::unordered_map<int64_t, std::string> &noteIdToDeck)
        {
            std::vector<int64_t> allCardIds;
            for (const auto &note : notes)
                for (auto cid : note.cardIds)
                    allCardIds.push_back(cid);

            ctx.worker().log(AC_LOG_INFO, "Chunk " + std::to_string(chunkIndex) + ": " +
                                              std::to_string(notes.size()) + " notes, " +
                                              std::to_string(allCardIds.size()) + " card IDs for cardsInfo");

            if (allCardIds.empty())
                return;

            std::string cardsReq = buildCardsInfoRequest(allCardIds);
            auto cardsRes = httpPostJsonWithRetry(ctx.url(), cardsReq, ctx.timeoutMs(), retries, backoff);
            if (!cardsRes.ok())
            {
                ctx.worker().log(AC_LOG_WARN, "cardsInfo HTTP failed for chunk " +
                                                  std::to_string(chunkIndex) + ": " + cardsRes.error);
                return;
            }

            auto deckMap = parseCardsInfoDeckMap(cardsRes.body);
            ctx.worker().log(AC_LOG_INFO, "cardsInfo returned " + std::to_string(deckMap.size()) + " note\xe2\x86\x92" "deck mappings");
            int logged = 0;
            for (const auto &[nid, dk] : deckMap)
            {
                if (logged++ >= 3)
                    break;
                ctx.worker().log(AC_LOG_INFO, "  noteId=" + std::to_string(nid) + " \xe2\x86\x92 deck=\"" + dk + "\"");
            }
            noteIdToDeck.insert(deckMap.begin(), deckMap.end());
        }

        // Find a field value by primary name with case-insensitive fallbacks.
        std::string findFieldValue(const std::map<std::string, std::string> &fields,
                                   const std::string &primaryField,
                                   const std::vector<std::string> &fallbacks)
        {
            auto it = fields.find(primaryField);
            if (it != fields.end() && !it->second.empty())
                return it->second;

            for (const auto &fb : fallbacks)
            {
                it = fields.find(fb);
                if (it != fields.end() && !it->second.empty())
                    return it->second;

                std::string fbLower = fb;
                std::transform(fbLower.begin(), fbLower.end(), fbLower.begin(),
                               [](unsigned char c)
                               { return static_cast<char>(std::tolower(c)); });
                for (const auto &[key, val] : fields)
                {
                    std::string keyLower = key;
                    std::transform(keyLower.begin(), keyLower.end(), keyLower.begin(),
                                   [](unsigned char c)
                                   { return static_cast<char>(std::tolower(c)); });
                    if (keyLower == fbLower && !val.empty())
                        return val;
                }
            }
            return "";
        }

        // Detect JLPT level from tags (returns "N1"-"N5" or empty string).
        std::string detectJlptLevel(const std::vector<std::string> &tags)
        {
            for (const auto &tag : tags)
            {
                std::string tagLower = tag;
                std::transform(tagLower.begin(), tagLower.end(), tagLower.begin(),
                               [](unsigned char c)
                               { return static_cast<char>(std::tolower(c)); });
                for (int n = 1; n <= 5; ++n)
                {
                    if (tagLower.find("n" + std::to_string(n)) != std::string::npos)
                        return "N" + std::to_string(n);
                }
            }
            return "";
        }

        // Log diagnostic info when surface field is empty.
        void logEmptySurfaceWarning(AcWorker &worker, const AnkiNoteInfo &note)
        {
            std::string fieldNames;
            for (const auto &fn : note.fieldOrder)
            {
                if (!fieldNames.empty())
                    fieldNames += ", ";
                fieldNames += "\"" + fn + "\"";
            }
            if (fieldNames.empty())
            {
                for (const auto &[k, v] : note.fields)
                {
                    if (!fieldNames.empty())
                        fieldNames += ", ";
                    fieldNames += "\"" + k + "\"";
                }
            }
            worker.log(AC_LOG_WARN,
                        "Skipping note " + std::to_string(note.noteId) +
                            ": empty surface. Model=\"" + note.modelName +
                            "\", fields=[" + fieldNames + "]");
        }

    } // anonymous namespace

    AcResult AcImporter::importDue(const std::string &query, int limit,
                                   const std::atomic<bool> &cancel)
    {
        AcResult result{};
        result.error_code = AC_OK;
        result.count = 0;
        result.note_id = 0;
        result.error_message = nullptr;

        auto &worker = ctx_.worker();

        // Build query: start with user-supplied query (or "is:due")
        std::string baseQuery = query.empty() ? "is:due" : query;

        // Extract deck name from query for storage
        importedDeckName_ = extractDeckNameFromQuery(baseQuery);

        // Augment with settings-based filters if user query is the default
        if (query.empty())
            baseQuery = augmentQueryFromSettings(baseQuery);

        worker.log(AC_LOG_INFO, "Starting import: query=\"" + baseQuery + "\" limit=" + std::to_string(limit));

        // Step 1: findNotes
        worker.reportProgress(5, "fetch", "Finding notes...");
        std::string findReq = buildFindNotesRequest(baseQuery);
        worker.log(AC_LOG_DEBUG, "findNotes request body: " + findReq);
        static constexpr int backoff[] = {1000, 3000};
        auto httpRes = httpPostJsonWithRetry(ctx_.url(), findReq, ctx_.timeoutMs(), 2, backoff);

        if (!httpRes.ok())
        {
            worker.log(AC_LOG_ERROR, "findNotes HTTP failed: " + httpRes.error);
            result.error_code = httpRes.error.find("timed out") != std::string::npos
                                    ? AC_ERR_TIMEOUT
                                    : AC_ERR_CONNECTION;
            return result;
        }

        worker.log(AC_LOG_DEBUG, "findNotes response body: " + httpRes.body);

        auto noteIds = parseFindNotesResponse(httpRes.body);
        worker.log(AC_LOG_INFO, "Found " + std::to_string(noteIds.size()) + " note IDs" +
                                    (noteIds.empty() ? " (query returned nothing)" : ""));

        // Fallback: if deck query returned 0 notes, try with wildcard for sub-decks
        if (noteIds.empty() && baseQuery.find("deck:") != std::string::npos)
            noteIds = retryFindNotesWithWildcard(ctx_, baseQuery, backoff, 2);

        worker.reportProgress(10, "fetch", "Found " + std::to_string(noteIds.size()) + " note IDs");

        if (noteIds.empty())
        {
            result.error_code = AC_OK;
            result.count = 0;
            return result;
        }

        // Step 2: Apply limit
        if (limit > 0 && static_cast<int>(noteIds.size()) > limit)
        {
            noteIds.resize(static_cast<size_t>(limit));
        }

        if (cancel.load())
        {
            result.error_code = AC_ERR_CANCELLED;
            return result;
        }

        // Step 3: Batch notesInfo in chunks of 100
        constexpr size_t CHUNK_SIZE = 100;
        size_t totalChunks = (noteIds.size() + CHUNK_SIZE - 1) / CHUNK_SIZE;
        int importedCount = 0;

        for (size_t chunk = 0; chunk < totalChunks; ++chunk)
        {
            if (cancel.load())
            {
                result.error_code = AC_ERR_CANCELLED;
                result.count = importedCount;
                return result;
            }

            size_t start = chunk * CHUNK_SIZE;
            size_t end = (std::min)(start + CHUNK_SIZE, noteIds.size());
            std::vector<int64_t> chunkIds(noteIds.begin() + static_cast<ptrdiff_t>(start),
                                          noteIds.begin() + static_cast<ptrdiff_t>(end));

            int progress = 10 + static_cast<int>(80.0 * (chunk + 1) / totalChunks);
            worker.reportProgress(progress, "fetch",
                                  "Fetching details chunk " + std::to_string(chunk + 1) + "/" + std::to_string(totalChunks));

            std::string infoReq = buildNotesInfoRequest(chunkIds);
            auto infoRes = httpPostJsonWithRetry(ctx_.url(), infoReq, ctx_.timeoutMs(), 2, backoff);

            if (!infoRes.ok())
            {
                worker.log(AC_LOG_WARN, "Failed to fetch chunk " + std::to_string(chunk + 1));
                continue;
            }

            auto notes = parseNotesInfoResponse(infoRes.body);

            // Step 3b: Fetch real deck names via cardsInfo for this chunk
            fetchDeckMappings(ctx_, notes, chunk + 1, backoff, 2, noteIdToDeck_);

            // Step 4: Normalize and upsert
            for (const auto &note : notes)
            {
                auto item = normalize(note);
                if (!item)
                {
                    continue; // normalize() already logs the skip with field details
                }
                ctx_.store().insertOrReplaceStudyItem(*item);
                ++importedCount;
            }
        }

        // Step 5: Update sync_meta
        worker.reportProgress(95, "store", "Stored " + std::to_string(importedCount) + " items");

        auto now = std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
        ctx_.store().writeSyncMeta("last_import_timestamp", now);
        ctx_.store().writeSyncMeta("last_import_count", std::to_string(importedCount));
        ctx_.store().writeSyncMeta("last_import_query", baseQuery);

        result.error_code = AC_OK;
        result.count = importedCount;
        worker.log(AC_LOG_INFO, "Import complete: " + std::to_string(importedCount) + " items");

        return result;
    }

    std::optional<StudyItemData> AcImporter::normalize(const AnkiNoteInfo &note) const
    {
        const auto &fm = ctx_.fieldMapping();

        std::string surface = findFieldValue(note.fields, fm.surface, {
                                                       "Expression", "Front", "Word", "Vocabulary",
                                                       "Vocab-Expression", "VocabExpression", "Japanese",
                                                       "Kanji", "Term", "Question", "Prompt",
                                                       "\xe6\xbc\xa2\xe5\xad\x97", // 漢字
                                                       "\xe5\x8d\x98\xe8\xaa\x9e", // 単語
                                                       "\xe8\xa1\xa8\xe7\x8f\xbe"  // 表現
                                                   });

        // Last resort: use the first field (order=0) from Anki — it's always the "front"
        if (surface.empty() && !note.fieldOrder.empty())
        {
            auto it = note.fields.find(note.fieldOrder[0]);
            if (it != note.fields.end() && !it->second.empty())
            {
                surface = it->second;
                ctx_.worker().log(AC_LOG_INFO,
                                  "Using first field \"" + note.fieldOrder[0] + "\" as surface for model \"" + note.modelName + "\"");
            }
        }

        if (surface.empty())
        {
            logEmptySurfaceWarning(ctx_.worker(), note);
            return std::nullopt;
        }

        StudyItemData item;
        item.ankiNoteId = note.noteId;
        item.modelName = note.modelName;
        item.surface = surface;
        item.reading = findFieldValue(note.fields, fm.reading, {
                                                "Reading", "Kana", "Pronunciation",
                                                "Vocab-Kana", "VocabKana", "Hiragana", "Furigana",
                                                "\xe3\x81\x8b\xe3\x81\xaa", // かな
                                                "\xe8\xaa\xad\xe3\x81\xbf"  // 読み
                                            });
        item.meaning = findFieldValue(note.fields, fm.meaning, {
                                                "Meaning", "Back", "English", "Definition", "Gloss",
                                                "Vocab-Meaning", "VocabMeaning", "Translation", "Answer",
                                                "\xe6\x84\x8f\xe5\x91\xb3" // 意味
                                            });
        item.exampleJa = findFieldValue(note.fields, fm.exampleJa, {"SentenceJa", "Sentence", "Example", "Context",
                                                 "Vocab-Sentence-Ja", "VocabSentenceJa",
                                                 "Sentence-Ja", "ExampleSentence"});
        item.exampleEn = findFieldValue(note.fields, fm.exampleEn, {"SentenceEn", "SentenceTranslation", "ExampleTranslation",
                                                 "Vocab-Sentence-En", "VocabSentenceEn",
                                                 "Sentence-En", "Sentence-English"});
        item.ankiMod = note.mod;

        // Tags
        std::string tagStr;
        for (const auto &tag : note.tags)
        {
            if (!tagStr.empty())
                tagStr += ' ';
            tagStr += tag;
        }
        item.tags = tagStr;

        // Detect JLPT level from tags
        item.jlptLevel = detectJlptLevel(note.tags);

        // Card IDs as JSON array
        std::string cardIds = "[";
        for (size_t i = 0; i < note.cardIds.size(); ++i)
        {
            if (i > 0)
                cardIds += ",";
            cardIds += std::to_string(note.cardIds[i]);
        }
        cardIds += "]";
        item.ankiCardIds = cardIds;

        // Deck name: prefer cardsInfo lookup, then query-extracted name, then default
        auto deckIt = noteIdToDeck_.find(note.noteId);
        if (deckIt != noteIdToDeck_.end())
            item.deckName = deckIt->second;
        else if (!importedDeckName_.empty())
            item.deckName = importedDeckName_;
        else
            item.deckName = ctx_.defaultDeck();

        return item;
    }

} // namespace Anki
