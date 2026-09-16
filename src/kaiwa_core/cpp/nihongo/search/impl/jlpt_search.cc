#include "nihongo/jlpt_search.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "metrics/profiler.hpp"
namespace Search
{
static const std::vector<char32_t> delims = {U'{', U'(', U'|', U'['};

size_t JlptSearch::stringDelimeter(std::u32string_view str) const
{
    RECORD_CALL();
    size_t earlier_pos = std::string::npos;
    for (const auto &d : delims)
    {
        auto pos = str.find(d);
        if (pos != std::string::npos && earlier_pos > pos)
        {
            earlier_pos = pos;
        }
    }
    return earlier_pos == std::string::npos ? std::string::npos : earlier_pos;
}

std::vector<uint32_t> JlptSearch::get_words(uint32_t level) const
{
    RECORD_CALL();
    try
    {
        std::vector<std::uint32_t> result;
        if (level == 0)
        {
            LOG_DEBUG("Level is 0, returning the whole list\n");
            SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM JLPT;");
            while (entryIDs.executeStep())
            {
                result.push_back(std::stoi(entryIDs.getColumn("ID")));
            }
            return result;
        }

        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM JLPT WHERE level=?;");
        entryIDs.bind(1, level);
        while (entryIDs.executeStep())
        {
            result.push_back(std::stoi(entryIDs.getColumn("ID")));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
}

std::vector<uint32_t> JlptSearch::get_voiced_words(uint32_t level) const
{
    RECORD_CALL();
    try
    {
        std::vector<std::uint32_t> result;
        SQLite::Statement entryIDs(*base_->getDatabase(),
                                   "SELECT ID FROM JLPT WHERE level=? and word in (select plain_form from "
                                   "TatoebaIndices where TatoebaID in (SELECT ID from TatoebaAudio))");
        entryIDs.bind(1, level);
        while (entryIDs.executeStep())
        {
            result.push_back(std::stoi(entryIDs.getColumn("ID")));
        }
        return result;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
}

std::string JlptSearch::get_word_by_id(uint32_t id) const
{
    RECORD_CALL();
    try
    {
        // A primary-key lookup that cost 211 us because it built a fresh
        // statement every call - 124,066 of them in one test run. The
        // cached path in jmdict_search does more work for 20.7 us.
        static constexpr const char SQL[] = "SELECT word FROM JLPT WHERE ID=?;";
        auto &entryIDs = stmtCache_.get(*base_->getDatabase(), SQL);
        entryIDs.bind(1, id);
        if (entryIDs.executeStep())
        {
            return entryIDs.getColumn("word");
        }
        return std::string();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::string();
    }
}

uint32_t JlptSearch::level_by_word(const std::string &word) const
{
    RECORD_CALL();
    try
    {
        static constexpr const char SQL[] = "SELECT level FROM JLPT WHERE word=?;";
        auto &query = stmtCache_.get(*base_->getDatabase(), SQL);
        query.bind(1, word);
        if (query.executeStep())
        {
            return static_cast<uint32_t>(query.getColumn(0).getInt());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return 0;
}

uint32_t JlptSearch::get_id_by_word(const std::string &word) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM JLPT WHERE word=?;");
        entryIDs.bind(1, word);
        if (entryIDs.executeStep())
        {
            return std::stoi(entryIDs.getColumn("ID"));
        }
        return 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return 0;
    }
}
} // namespace Search