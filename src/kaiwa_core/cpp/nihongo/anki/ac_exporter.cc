/**
 * @file ac_exporter.cc
 * @brief Add-note pipeline implementation with 3-layer deduplication.
 */

#include "ac_exporter.hpp"
#include "ac_context.hpp"
#include "ac_http.hpp"
#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <set>
#include <sstream>

namespace Anki
{
    using enum AcErrorCode;
    using enum AcLogLevel;

    namespace
    {
        // Pre-fetch existing expressions from a deck for batch dedup optimization.
        std::set<std::string, std::less<>> prefetchExistingExpressions(
            const AcContext &ctx, const std::string &deck, const std::atomic<bool> &cancel)
        {
            std::set<std::string, std::less<>> existing;

            std::string prefetchReq = buildFindNotesRequest("deck:" + deck);
            auto prefetchRes = httpPostJson(ctx.url(), prefetchReq, ctx.timeoutMs());
            if (!prefetchRes.ok())
                return existing;

            auto prefetchIds = parseFindNotesResponse(prefetchRes.body);
            if (prefetchIds.empty())
                return existing;

            constexpr size_t CHUNK = 100;
            for (size_t i = 0; i < prefetchIds.size(); i += CHUNK)
            {
                if (cancel.load())
                    break;
                size_t end = (std::min)(i + CHUNK, prefetchIds.size());
                std::vector<int64_t> chunk(prefetchIds.begin() + static_cast<ptrdiff_t>(i),
                                           prefetchIds.begin() + static_cast<ptrdiff_t>(end));
                auto infoReq = buildNotesInfoRequest(chunk);
                auto infoRes = httpPostJson(ctx.url(), infoReq, ctx.timeoutMs());
                if (!infoRes.ok())
                    continue;

                auto infos = parseNotesInfoResponse(infoRes.body);
                for (const auto &info : infos)
                {
                    auto it = info.fields.find(ctx.fieldMapping().surface);
                    if (it != info.fields.end() && !it->second.empty())
                        existing.insert(it->second);
                }
            }

            return existing;
        }
    } // anonymous namespace

    std::string AcExporter::resolveField(const AcNoteFields & /*note*/, const char *val,
                                         const std::string &def) const
    {
        if (val && val[0] != '\0')
            return val;
        return def;
    }

    std::map<std::string, std::string, std::less<>> AcExporter::buildFieldMap(const AcNoteFields &note) const
    {
        const auto &fm = ctx_.fieldMapping();
        std::map<std::string, std::string, std::less<>> fields;

        fields[fm.surface] = note.surface ? note.surface : "";
        fields[fm.reading] = note.reading ? note.reading : "";
        fields[fm.meaning] = note.meaning ? note.meaning : "";
        fields[fm.exampleJa] = note.example_ja ? note.example_ja : "";
        fields[fm.exampleEn] = note.example_en ? note.example_en : "";

        return fields;
    }

    std::vector<std::string> AcExporter::buildTags(const AcNoteFields &note) const
    {
        std::vector<std::string> tags;
        const auto &prefix = ctx_.tagPrefix();

        if (!prefix.empty())
        {
            tags.push_back(prefix);
        }

        // Parse user tags
        if (note.tags && note.tags[0] != '\0')
        {
            std::istringstream iss(note.tags);
            std::string tag;
            while (iss >> tag)
            {
                if (bool isJlptTag = tag.size() >= 2 && tag.size() <= 3 &&
                                     (tag[0] == 'N' || tag[0] == 'n') &&
                                     tag[1] >= '1' && tag[1] <= '5';
                    !isJlptTag)
                {
                    tags.push_back(tag);
                    continue;
                }
                std::string lower = tag;
                std::transform(lower.begin(), lower.end(), lower.begin(),
                               [](unsigned char c)
                               { return static_cast<char>(std::tolower(c)); });
                if (!prefix.empty())
                {
                    tags.push_back(prefix + "::jlpt-" + lower);
                }
            }
        }

        return tags;
    }

    AcResult AcExporter::addNote(const AcNoteFields &note, const std::atomic<bool> &cancel)
    {
        AcResult result{};
        result.error_code = AC_OK;
        result.count = 0;
        result.note_id = 0;
        result.error_message = nullptr;

        auto &worker = ctx_.worker();

        // Validate
        if (!note.surface || note.surface[0] == '\0')
        {
            result.error_code = AC_ERR_INVALID_ARG;
            return result;
        }

        // Trim surface for comparison
        std::string surface = note.surface;

        // Check for whitespace-only
        if (bool allWhitespace = std::all_of(surface.begin(), surface.end(),
                                             [](unsigned char c) { return std::isspace(c) != 0; });
            allWhitespace)
        {
            result.error_code = AC_ERR_INVALID_ARG;
            return result;
        }

        std::string deck = resolveField(note, note.deck, ctx_.defaultDeck());
        std::string model = resolveField(note, note.model, ctx_.defaultModel());

        worker.log(AC_LOG_INFO, "Adding note: surface=\"" + surface + "\" deck=\"" + deck + "\"");

        // Layer 1: Local DB check
        if (ctx_.store().findExportedNote(surface, deck))
        {
            worker.log(AC_LOG_INFO, "Duplicate (local DB): " + surface);
            result.error_code = AC_ERR_DUPLICATE;
            return result;
        }

        if (cancel.load())
        {
            result.error_code = AC_ERR_CANCELLED;
            return result;
        }

        // Layer 2: Remote findNotes check
        std::string findQuery = "\"deck:" + deck + "\" \"" +
                                ctx_.fieldMapping().surface + ":" + surface + "\"";
        std::string findReq = buildFindNotesRequest(findQuery);
        auto findRes = httpPostJson(ctx_.url(), findReq, ctx_.timeoutMs());

        {
            auto ids = findRes.ok() ? parseFindNotesResponse(findRes.body)
                                     : std::vector<int64_t>{};
            if (!ids.empty())
            {
                worker.log(AC_LOG_INFO, "Duplicate (remote): " + surface);
                // Record in local DB
                ExportedNoteData en;
                en.deckName = deck;
                en.modelName = model;
                en.surface = surface;
                en.reading = note.reading ? note.reading : "";
                en.meaning = note.meaning ? note.meaning : "";
                en.status = "duplicate";
                ctx_.store().insertExportedNote(en);
                result.error_code = AC_ERR_DUPLICATE;
                return result;
            }
        }

        if (cancel.load())
        {
            result.error_code = AC_ERR_CANCELLED;
            return result;
        }

        // Insert pending entry
        ExportedNoteData en;
        en.deckName = deck;
        en.modelName = model;
        en.surface = surface;
        en.reading = note.reading ? note.reading : "";
        en.meaning = note.meaning ? note.meaning : "";
        en.status = "pending";

        // Build tags string
        auto tagVec = buildTags(note);
        std::string tagStr;
        for (const auto &t : tagVec)
        {
            if (!tagStr.empty())
                tagStr += ' ';
            tagStr += t;
        }
        en.tags = tagStr;

        int64_t rowId = ctx_.store().insertExportedNote(en);

        // Layer 3: addNote request
        auto fieldMap = buildFieldMap(note);

        std::string addReq = buildAddNoteRequest(deck, model, fieldMap, tagVec, false, "deck");
        worker.log(AC_LOG_DEBUG, "addNote request: " + addReq);

        static constexpr std::array<int, 2> backoff = {1000, 3000};
        auto addRes = httpPostJsonWithRetry(ctx_.url(), addReq, ctx_.timeoutMs(), 2, backoff.data());

        if (!addRes.ok())
        {
            ctx_.store().updateExportedNoteStatus(rowId, "failed", 0, addRes.error);
            result.error_code = addRes.error.contains("timed out")
                                    ? AC_ERR_TIMEOUT
                                    : AC_ERR_CONNECTION;
            return result;
        }

        std::string parseError;
        if (int64_t noteId = parseAddNoteResponse(addRes.body, parseError);
            noteId > 0)
        {
            // Success
            ctx_.store().updateExportedNoteStatus(rowId, "confirmed", noteId);
            result.error_code = AC_OK;
            result.note_id = noteId;
            result.count = 1;
            worker.log(AC_LOG_INFO, std::format("Added note ID: {}", noteId));
        }
        else if (noteId == 0)
        {
            // Duplicate
            ctx_.store().updateExportedNoteStatus(rowId, "duplicate", 0, parseError);
            result.error_code = AC_ERR_DUPLICATE;
            worker.log(AC_LOG_INFO, "Duplicate (AnkiConnect): " + surface);
        }
        else
        {
            // Error
            ctx_.store().updateExportedNoteStatus(rowId, "failed", 0, parseError);
            result.error_code = AC_ERR_ANKI;
            worker.log(AC_LOG_ERROR, "addNote error: " + parseError);
        }

        return result;
    }

    AcResult AcExporter::addBatch(const AcNoteFields *notes, int count,
                                  std::atomic<bool> &cancel)
    {
        AcResult result{};
        result.error_code = AC_OK;
        result.count = 0;
        result.note_id = 0;
        result.error_message = nullptr;

        auto &worker = ctx_.worker();

        if (!notes || count <= 0)
        {
            result.error_code = AC_ERR_INVALID_ARG;
            return result;
        }

        worker.log(AC_LOG_INFO, std::format("Starting batch add: {} items", count));

        // Pre-fetch optimization: get existing expressions in default deck
        std::string defaultDeck = ctx_.defaultDeck();
        auto existingExpressions = prefetchExistingExpressions(ctx_, defaultDeck, cancel);

        worker.log(AC_LOG_INFO, std::format("Pre-fetch found {} existing expressions", existingExpressions.size()));

        int added = 0;
        int skipped = 0;
        int failed = 0;

        for (int i = 0; i < count; ++i)
        {
            if (cancel.load())
            {
                result.error_code = AC_ERR_CANCELLED;
                result.count = added;
                worker.log(AC_LOG_INFO, std::format("Batch cancelled at {}/{}", i, count));
                return result;
            }

            auto percent = static_cast<int>(100.0 * (i + 1) / count);
            worker.reportProgress(percent, "add",
                                  std::format("Adding {}/{}", i + 1, count));

            const auto &note = notes[i];
            if (!note.surface || note.surface[0] == '\0')
            {
                ++skipped;
                continue;
            }

            std::string surface = note.surface;

            // Check pre-fetched expressions
            if (existingExpressions.contains(surface))
            {
                ++skipped;
                worker.log(AC_LOG_DEBUG, "Skipped (pre-fetch): " + surface);
                continue;
            }

            // Check local DB
            if (std::string deck = note.deck && note.deck[0] != '\0' ? note.deck : defaultDeck;
                ctx_.store().findExportedNote(surface, deck))
            {
                ++skipped;
                worker.log(AC_LOG_DEBUG, "Skipped (local DB): " + surface);
                continue;
            }

            // Try to add
            auto noteResult = addNote(note, cancel);

            if (noteResult.error_code == AC_OK)
            {
                ++added;
                existingExpressions.insert(surface); // Update set
            }
            else if (noteResult.error_code == AC_ERR_DUPLICATE)
            {
                ++skipped;
            }
            else if (noteResult.error_code == AC_ERR_CANCELLED)
            {
                result.error_code = AC_ERR_CANCELLED;
                result.count = added;
                return result;
            }
            else
            {
                ++failed;
                worker.log(AC_LOG_WARN, "Failed to add: " + surface);
                // Continue with remaining items
            }
        }

        result.error_code = failed > 0 && added == 0 ? AC_ERR_ANKI : AC_OK;
        result.count = added;
        worker.log(AC_LOG_INFO, std::format("Batch complete: {} added, {} skipped, {} failed",
                                            added, skipped, failed));

        return result;
    }

} // namespace Anki
