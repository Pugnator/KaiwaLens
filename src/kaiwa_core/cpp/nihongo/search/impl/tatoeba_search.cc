#include <cstdint>
#include <format>
#include <set>
#include <regex>
#include <iostream>
#include <cstddef>

#include "utils.hh"
#include "nihongo/tatoeba_search.hh"
#include "nihongo/nihongo.hh"
#include <SQLiteCpp/SQLiteCpp.h>
#include "logger/log.hpp"
#include "metrics/profiler.hh"

namespace TatoebaSearchStrategies
{
std::vector<uint32_t> ReadingStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("ReadingStrategy: {}\n", request.getStringToSearch());
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*db->getDatabase(), "SELECT TatoebaID FROM TatoebaIndices WHERE reading LIKE ? AND "
                                                       "good_example in (?, ?) ORDER BY TatoebaID ASC;");

        LOG_DEBUG("Is there an indice with a reading like '{}'?\n", request.getStringToSearch());
        entryIDs.bind(1, request.getStringToSearch());
        if (request.shouldSearchOnlyGoodExamples())
        {
            entryIDs.bind(2, 1);
            entryIDs.bind(3, 1);
        }
        else
        {
            entryIDs.bind(2, 0);
            entryIDs.bind(3, 1);
        }
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("TatoebaID").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> KanjiStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("KanjiStrategy: {}\n", request.getStringToSearch());
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*db->getDatabase(), "SELECT TatoebaID FROM TatoebaIndices WHERE plain_form LIKE ? "
                                                       "AND good_example in (?, ?) ORDER BY TatoebaID ASC;");

        LOG_DEBUG("Is there an indice with a writing like '{}'?\n", request.getStringToSearch());
        entryIDs.bind(1, request.getStringToSearch());
        if (request.shouldSearchOnlyGoodExamples())
        {
            entryIDs.bind(2, 1);
            entryIDs.bind(3, 1);
        }
        else
        {
            entryIDs.bind(2, 0);
            entryIDs.bind(3, 1);
        }
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("TatoebaID").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> InflectionStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("InflectionStrategy: {}\n", request.getStringToSearch());
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*db->getDatabase(), "SELECT TatoebaID FROM TatoebaIndices WHERE as_written LIKE ? "
                                                       "AND good_example in (?, ?) ORDER BY TatoebaID ASC;");

        LOG_DEBUG("Is there an example sentence with a translation containing '{}'?\n", request.getStringToSearch());
        std::string searchString = "%" + request.getStringToSearch() + "%";
        entryIDs.bind(1, searchString);
        if (request.shouldSearchOnlyGoodExamples())
        {
            entryIDs.bind(2, 1);
            entryIDs.bind(3, 1);
        }
        else
        {
            entryIDs.bind(2, 0);
            entryIDs.bind(3, 1);
        }
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("TatoebaID").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> TranslationStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("TranslationStrategy: {}\n", request.getStringToSearch());
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*db->getDatabase(),
                                   "SELECT "
                                   "TatoebaJPNExamples.ID "
                                   "FROM "
                                   "TatoebaJPNExamples "
                                   "JOIN "
                                   "TatoebaJPNENGLinks ON TatoebaJPNExamples.ID = TatoebaJPNENGLinks.JPNID "
                                   "JOIN "
                                   "TatoebaENGExamples ON TatoebaJPNENGLinks.ENGID = TatoebaENGExamples.ID "
                                   "WHERE "
                                   "TatoebaENGExamples.example LIKE ?;");

        LOG_DEBUG("Is there an example sentence with a translation containing '{}'?\n", request.getStringToSearch());
        std::string searchString = "%" + request.getStringToSearch() + "%";
        entryIDs.bind(1, searchString);
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("ID").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> CompositeStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("Tatoeba Search Request: {}\n", request.getStringToSearch());
    std::set<uint32_t> uniqueResults;
    for (const auto &strategy : strategies)
    {
        LOG_DEBUG("Strategy: {}\n", strategy->name());
        auto ids = strategy->search(request);
        uniqueResults.insert(ids.begin(), ids.end());
    }
    LOG_DEBUG("Unique results: {}\n", uniqueResults.size());
    return std::vector<uint32_t>(uniqueResults.begin(), uniqueResults.end());
}
} // namespace TatoebaSearchStrategies

namespace Search
{
std::vector<std::pair<std::string, std::string>> TatoebaSearch::words_of_sentence(uint32_t id) const
{
    RECORD_CALL();
    std::vector<std::pair<std::string, std::string>> result;
    try
    {
        // idx_tatoeba_indices_tatoebaid (spec 032 T057).
        static constexpr const char SQL[] =
            "SELECT plain_form, reading FROM TatoebaIndices WHERE TatoebaID=? ORDER BY ID;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn(0).getString(), stmt.getColumn(1).getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return result;
}

std::vector<uint32_t> TatoebaSearch::sentence_ids() const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement stmt(*base_->getDatabase(),
                               "SELECT DISTINCT TatoebaID FROM TatoebaIndices ORDER BY TatoebaID;");
        while (stmt.executeStep())
        {
            result.push_back(static_cast<uint32_t>(stmt.getColumn(0).getInt64()));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return result;
}

std::vector<uint32_t> TatoebaSearch::examples_for_plain_form(const std::string &plain_form, std::size_t limit) const
{
    RECORD_CALL();

    // LRU only for the default (no limit) case
    if (limit == 0)
    {
        if (auto hit = plainFormCache_.get(plain_form))
        {
            return *hit;
        }
    }

    try
    {
        std::vector<uint32_t> result;
        if (limit > 0)
        {
            // No ORDER BY with a limit. The index is on plain_form alone, so
            // ordering by TatoebaID sorts every matching row in a temp B-tree
            // before the limit applies: 28,678 rows for する, 29 ms a call,
            // measured 2026-09-25 (#380); the index scan stops at the limit
            // without it, 10 us. Index order is fixed for a given corpus, so
            // the card still gets the same examples each time.
            static constexpr const char SQL_LIM[] = "SELECT TatoebaID FROM TatoebaIndices WHERE plain_form=? LIMIT ?;";
            auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL_LIM);
            stmt.bind(1, plain_form);
            stmt.bind(2, static_cast<int32_t>(limit));
            while (stmt.executeStep())
            {
                result.push_back(stmt.getColumn("TatoebaID"));
            }
        }
        else
        {
            static constexpr const char SQL_ALL[] =
                "SELECT TatoebaID FROM TatoebaIndices WHERE plain_form=? ORDER BY TatoebaID ASC;";
            auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL_ALL);
            stmt.bind(1, plain_form);
            while (stmt.executeStep())
            {
                result.push_back(stmt.getColumn("TatoebaID"));
            }
            plainFormCache_.put(plain_form, result);
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

std::vector<uint32_t> TatoebaSearch::voiced_examples_for_plain_form(const std::string &plain_form,
                                                                    std::size_t limit) const
{
    RECORD_CALL();
    LOG_DEBUG("Searching for the plain form '{}' with audio\n", plain_form);
    try
    {
        std::vector<uint32_t> result;
        std::string query = "SELECT TatoebaID "
                            "FROM TatoebaIndices "
                            "WHERE plain_form = ? "
                            "AND TatoebaID IN (SELECT ID FROM TatoebaAudio) "
                            "ORDER BY TatoebaID ASC";
        if (limit > 0)
        {
            query.append(" LIMIT ?");
        }
        query.push_back(';');

        SQLite::Statement requestStmt(*base_->getDatabase(), query);
        requestStmt.bind(1, plain_form);
        if (limit > 0)
        {
            requestStmt.bind(2, static_cast<int32_t>(limit));
        }
        while (requestStmt.executeStep())
        {
            result.push_back(requestStmt.getColumn("TatoebaID"));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

std::string TatoebaSearch::url_for_audio_example(uint32_t id) const
{
    RECORD_CALL();
    std::string url = std::format("https://tatoeba.org/en/audio/download/{}", id);
    LOG_DEBUG("Downloading link for the audio for the sentence {}: {}\n", id, url);
    return url;
}

std::string TatoebaSearch::author_for_audio_example(uint32_t id) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT Author FROM TatoebaAudio WHERE AudioID=?;");
        entryIDs.bind(1, id);

        if (entryIDs.executeStep())
        {
            return entryIDs.getColumn("Author");
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("SQL Exception", e);
    }
    return std::string();
}

std::string TatoebaSearch::license_for_audio_example(uint32_t id) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT License FROM TatoebaAudio WHERE AudioID=?;");
        entryIDs.bind(1, id);

        if (entryIDs.executeStep())
        {
            return entryIDs.getColumn("License");
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("SQL Exception", e);
    }
    return std::string();
}

std::vector<uint32_t> TatoebaSearch::example_ids_by_reading(const std::string &reading, std::size_t limit) const
{
    RECORD_CALL();
    try
    {
        std::vector<uint32_t> result;
        if (limit > 0)
        {
            // Same reasoning as examples_for_plain_form: the reading index
            // alone cannot serve ORDER BY TatoebaID, so a common reading paid
            // a full sort for its first 30 rows. Prepared once, too - this
            // used to prepare a fresh statement on every call.
            static constexpr const char SQL_LIM[] = "SELECT TatoebaID FROM TatoebaIndices WHERE reading=? LIMIT ?;";
            auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL_LIM);
            stmt.bind(1, reading);
            stmt.bind(2, static_cast<int32_t>(limit));
            while (stmt.executeStep())
            {
                result.push_back(stmt.getColumn("TatoebaID"));
            }
            return result;
        }
        static constexpr const char SQL_ALL[] =
            "SELECT TatoebaID FROM TatoebaIndices WHERE reading=? ORDER BY TatoebaID ASC;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL_ALL);
        stmt.bind(1, reading);
        while (stmt.executeStep())
        {
            result.push_back(stmt.getColumn("TatoebaID"));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

std::vector<uint32_t> TatoebaSearch::example_ids_by_reading_with_audio(const std::string &reading,
                                                                       std::size_t limit) const
{
    RECORD_CALL();
    try
    {
        std::vector<uint32_t> result;
        std::string query =
            "SELECT TatoebaID FROM TatoebaIndices WHERE reading=? AND TatoebaID IN (SELECT ID FROM TatoebaAudio) "
            "ORDER BY TatoebaID ASC";
        if (limit > 0)
        {
            query.append(" LIMIT ?");
        }
        query.push_back(';');

        SQLite::Statement requestStmt(*base_->getDatabase(), query);
        requestStmt.bind(1, reading);
        if (limit > 0)
        {
            requestStmt.bind(2, static_cast<int32_t>(limit));
        }

        while (requestStmt.executeStep())
        {
            result.push_back(requestStmt.getColumn("TatoebaID"));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

std::vector<uint32_t> TatoebaSearch::example_ids_by_inflected_form(const std::string &inflected) const
{
    RECORD_CALL();
    try
    {
        std::vector<uint32_t> result;
        SQLite::Statement requestStmt(*base_->getDatabase(), "SELECT TatoebaID "
                                                             "FROM TatoebaIndices "
                                                             "WHERE as_written = ? "

                                                             "UNION "

                                                             "SELECT ID "
                                                             "FROM TatoebaJPNExamples "
                                                             "WHERE example LIKE ?;");
        requestStmt.bind(1, inflected);
        requestStmt.bind(2, "%" + inflected + "%");
        while (requestStmt.executeStep())
        {
            result.push_back(requestStmt.getColumn(0));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

std::vector<uint32_t> TatoebaSearch::example_ids_by_inflected_form_with_audio(const std::string &inflected) const
{
    RECORD_CALL();
    try
    {
        std::vector<uint32_t> result;
        SQLite::Statement requestStmt(*base_->getDatabase(), "SELECT TatoebaID "
                                                             "FROM TatoebaIndices "
                                                             "WHERE as_written = ? "
                                                             "AND TatoebaID IN (SELECT ID FROM TatoebaAudio) "

                                                             "UNION "

                                                             "SELECT ID "
                                                             "FROM TatoebaJPNExamples "
                                                             "WHERE example LIKE ? "
                                                             "AND ID IN (SELECT ID FROM TatoebaAudio);"

        );
        requestStmt.bind(1, inflected);
        requestStmt.bind(2, "%" + inflected + "%");
        while (requestStmt.executeStep())
        {
            result.push_back(requestStmt.getColumn(0));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

std::vector<uint32_t> TatoebaSearch::random_translated_examples(std::size_t count) const
{
    RECORD_CALL();
    try
    {
        // Sampling the links table gives only sentences that HAVE an English
        // translation, so callers never draw an id just to discard it. ORDER
        // BY RANDOM() scans the table, which is fine for a per-round call on
        // a worker thread (#351) -- do not put this on a hover path.
        static constexpr const char SQL[] = "SELECT DISTINCT JPNID FROM TatoebaJPNENGLinks ORDER BY RANDOM() LIMIT ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, static_cast<int64_t>(count));

        std::vector<uint32_t> result;
        result.reserve(count);
        while (stmt.executeStep())
        {
            result.push_back(stmt.getColumn(0));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

std::vector<uint32_t> TatoebaSearch::examples_containing(const std::string &text, std::size_t limit) const
{
    RECORD_CALL();
    if (text.empty())
    {
        return std::vector<uint32_t>();
    }
    try
    {
        // Full-table LIKE scan; a per-round call on a worker thread (#353),
        // never a hover path. Translated-only up front so callers never draw
        // an id just to discard it, random order so repeated rounds on the
        // same pattern see different sentences.
        static constexpr const char SQL[] =
            "SELECT ID FROM TatoebaJPNExamples WHERE example LIKE '%' || ? || '%' "
            "AND ID IN (SELECT JPNID FROM TatoebaJPNENGLinks) ORDER BY RANDOM() LIMIT ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, text);
        stmt.bind(2, static_cast<int64_t>(limit));

        std::vector<uint32_t> result;
        result.reserve(limit);
        while (stmt.executeStep())
        {
            result.push_back(stmt.getColumn(0));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

std::vector<uint32_t> TatoebaSearch::translated_examples_exactly(const std::string &sentence) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    if (sentence.empty())
    {
        return result;
    }
    try
    {
        // No index on the text: a scan, measured at about 25 ms on the
        // full corpus. Once per subtitle line, on the strip's worker.
        static constexpr const char SQL[] = "SELECT ID FROM TatoebaJPNExamples WHERE example = ? "
                                            "AND ID IN (SELECT JPNID FROM TatoebaJPNENGLinks) ORDER BY ID;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, sentence);
        while (stmt.executeStep())
        {
            result.push_back(stmt.getColumn(0));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return result;
}

std::string TatoebaSearch::tatoeba_example(uint32_t id) const
{
    RECORD_CALL();

    if (auto hit = exampleCache_.get(id))
    {
        return *hit;
    }

    try
    {
        static constexpr const char SQL[] = "SELECT example FROM TatoebaJPNExamples WHERE id=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            std::string ex = stmt.getColumn("example").getString();
            exampleCache_.put(id, ex);
            return ex;
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("SQL exception: {0}\r\n", e.what());
    }
    return std::string();
}

std::vector<std::string> TatoebaSearch::tatoeba_translation_eng(uint32_t id) const
{
    RECORD_CALL();
    try
    {
        static constexpr const char SQL[] =
            "SELECT TatoebaENGExamples.example "
            "FROM TatoebaENGExamples "
            "JOIN TatoebaJPNENGLinks ON TatoebaENGExamples.ID = TatoebaJPNENGLinks.ENGID "
            "WHERE TatoebaJPNENGLinks.JPNID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        std::vector<std::string> result;
        while (stmt.executeStep())
        {
            result.push_back(stmt.getColumn(0));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<std::string>();
}

std::vector<std::pair<uint32_t, std::string>> TatoebaSearch::tatoeba_translations_eng(uint32_t id) const
{
    RECORD_CALL();
    std::vector<std::pair<uint32_t, std::string>> result;
    try
    {
        static constexpr const char SQL[] =
            "SELECT TatoebaENGExamples.ID, TatoebaENGExamples.example "
            "FROM TatoebaENGExamples "
            "JOIN TatoebaJPNENGLinks ON TatoebaENGExamples.ID = TatoebaJPNENGLinks.ENGID "
            "WHERE TatoebaJPNENGLinks.JPNID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(static_cast<uint32_t>(stmt.getColumn(0).getInt64()), stmt.getColumn(1).getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return result;
}

std::vector<std::string> TatoebaSearch::tatoeba_translation_rus(uint32_t id) const
{
    RECORD_CALL();
    try
    {
        static constexpr const char SQL[] =
            "SELECT TatoebaRUSExamples.example "
            "FROM TatoebaRUSExamples "
            "JOIN TatoebaJPNRUSLinks ON TatoebaRUSExamples.ID = TatoebaJPNRUSLinks.RUSID "
            "WHERE TatoebaJPNRUSLinks.JPNID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        std::vector<std::string> result;
        while (stmt.executeStep())
        {
            result.push_back(stmt.getColumn(0));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<std::string>();
}

std::vector<uint32_t> TatoebaSearch::examples_by_english_text(const std::string &english_text, std::size_t limit) const
{
    RECORD_CALL();
    LOG_DEBUG("Searching for examples by English text: '{}'\n", english_text);

    // Return empty vector if search text is empty
    if (english_text.empty())
    {
        return std::vector<uint32_t>();
    }

    try
    {
        // Search for English translations that contain the search text (case-insensitive)
        // Then get the corresponding Japanese example IDs
        std::string query = "SELECT DISTINCT TatoebaJPNENGLinks.JPNID "
                            "FROM TatoebaENGExamples "
                            "JOIN TatoebaJPNENGLinks ON TatoebaENGExamples.ID = TatoebaJPNENGLinks.ENGID "
                            "WHERE TatoebaENGExamples.example LIKE ? COLLATE NOCASE "
                            "ORDER BY TatoebaJPNENGLinks.JPNID ASC";

        if (limit > 0)
        {
            query += std::format(" LIMIT {}", limit);
        }

        SQLite::Statement entryIDs(*base_->getDatabase(), query);

        // Use LIKE with wildcards for substring matching
        std::string search_pattern = "%" + english_text + "%";
        entryIDs.bind(1, search_pattern);

        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());

        std::vector<uint32_t> result;
        while (entryIDs.executeStep())
        {
            uint32_t jpn_id = entryIDs.getColumn(0).getUInt();
            result.push_back(jpn_id);
        }

        LOG_DEBUG("Found {} examples for English text '{}'\n", result.size(), english_text);
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return std::vector<uint32_t>();
}

uint32_t TatoebaSearch::audio_for_example(uint32_t id) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT AudioID FROM TatoebaAudio WHERE id=?;");
        entryIDs.bind(1, id);
        if (entryIDs.executeStep())
        {
            return entryIDs.getColumn("AudioID").getUInt();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return 0;
}

std::vector<uint32_t> TatoebaSearch::search(const SearchRequest::Ptr request) const
{
    RECORD_CALL();
    std::vector<std::shared_ptr<SearchStrategy>> strategies;

    strategies.push_back(std::make_shared<TatoebaSearchStrategies::ReadingStrategy>(base_));
    strategies.push_back(std::make_shared<TatoebaSearchStrategies::KanjiStrategy>(base_));
    strategies.push_back(std::make_shared<TatoebaSearchStrategies::TranslationStrategy>(base_));
    strategies.push_back(std::make_shared<TatoebaSearchStrategies::InflectionStrategy>(base_));

    auto strategy = std::make_shared<TatoebaSearchStrategies::CompositeStrategy>(strategies.begin(), strategies.end());
    return strategy->search(*request);
}
} // namespace Search