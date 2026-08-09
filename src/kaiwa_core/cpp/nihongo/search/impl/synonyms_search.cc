#include "nihongo/synonyms_search.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "metrics/profiler.hpp"

namespace Search
{
std::vector<std::string> SynonymsSearch::synonyms_by_word(const std::string &word) const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        SQLite::Statement query(*base_->getDatabase(), "SELECT synonymLemma FROM WordNetSynonyms WHERE wordLemma = ?");
        query.bind(1, word);
        while (query.executeStep())
        {
            result.emplace_back(query.getColumn(0).getText());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return result;
}

std::vector<std::string> SynonymsSearch::all_words() const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        SQLite::Statement query(*base_->getDatabase(), "SELECT DISTINCT wordLemma FROM WordNetSynonyms");
        while (query.executeStep())
        {
            result.emplace_back(query.getColumn(0).getText());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return result;
}
} // namespace Search