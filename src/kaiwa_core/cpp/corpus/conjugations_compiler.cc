#include "conjugations_compiler.hh"

#include "dict_search.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "nihongo/grammar/conjugation_tables.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "settings/manager.hh"
#include "utils.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <map>
#include <vector>

bool ConjugationsCompiler::createTables()
{
    RECORD_CALL();
    if (!drop())
    {
        return false;
    }
    const std::string query = SQLBuilder::CreateTableQuery(TableName::ConjugatedForms);
    LOG_DEBUG("Creating tables\r\n{}\n", query);
    try
    {
        base_->getDatabase()->exec(query);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
    return true;
}

bool ConjugationsCompiler::drop()
{
    RECORD_CALL();
    base_->dropTable(SQLBuilder::TableNameToString(TableName::ConjugatedForms).c_str());
    return true;
}

UpdateResult ConjugationsCompiler::compile(bool /*force*/)
{
    RECORD_CALL();
    using enum UpdateResult;
    if (!createTables())
    {
        return Error;
    }
    SQLite::Transaction tr(*base_->getDatabase());
    if (!parseDictionary(std::string{}))
    {
        return ParseError;
    }
    tr.commit();
    return Success;
}

bool ConjugationsCompiler::parseDictionary(const std::string & /*filename*/)
{
    RECORD_CALL();
    const auto started = std::chrono::steady_clock::now();

    // The entries, read from the corpus this table goes into.
    std::vector<uint32_t> ids;
    try
    {
        SQLite::Database corpus(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(corpus, "SELECT DISTINCT CAST(entry_id AS INTEGER) FROM POS ORDER BY 1;");
        while (query.executeStep())
        {
            ids.push_back(static_cast<uint32_t>(query.getColumn(0).getInt64()));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("ConjugatedForms: no JMdict to read ({}); import JMdict first\n", e.what());
        return false;
    }

    // The card's own lookups, so a headword and a part of speech are read
    // exactly as the card reads them.
    Search::DictSearch search;
    if (!search.jmdict)
    {
        LOG_INFO("ConjugatedForms: JMdict is not available\n");
        return false;
    }
    Grammar::WordAnalyzer analyzer;
    // Entries share a few thousand POS lists; ask Lua once per list.
    std::map<std::vector<std::string>, std::string> posOf;

    SQLite::Statement insert(*base_->getDatabase(),
                             std::format("INSERT INTO {}(entry_id, method, form) VALUES (?, ?, ?);",
                                         SQLBuilder::TableNameToString(TableName::ConjugatedForms)));
    std::size_t entries = 0;
    std::size_t rows = 0;
    for (const uint32_t id : ids)
    {
        const std::vector<std::string> posTexts = search.jmdict->pos_by_id(id);
        auto pos = posOf.find(posTexts);
        if (pos == posOf.end())
        {
            pos = posOf.emplace(posTexts, Grammar::ConjugationTables::entryPos(posTexts)).first;
        }
        if (pos->second.empty())
        {
            continue;
        }
        const auto kanji = search.jmdict->kanji_by_id(id);
        const auto readings = kanji.empty() ? search.jmdict->reading_by_id(id) : std::vector<std::string>{};
        const std::string headword = !kanji.empty() ? kanji.front() : (!readings.empty() ? readings.front() : "");
        if (headword.empty())
        {
            continue;
        }
        const auto table = analyzer.conjugationTable(headword, pos->second);
        if (table.size() < 2)
        {
            continue; // the dictionary form alone is no table
        }
        for (const auto &row : table)
        {
            insert.bind(1, static_cast<int64_t>(id));
            insert.bind(2, row.method);
            insert.bind(3, row.conjugation);
            insert.exec();
            insert.reset();
        }
        ++entries;
        rows += table.size();
    }
    LOG_INFO("ConjugatedForms: {} rows for {} of {} entries ({} part-of-speech lists) in {} s\n", rows, entries,
             ids.size(), posOf.size(),
             std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count());
    return entries > 0;
}

std::unique_ptr<ConjugationsCompiler> ConjugationsCompiler::Create(const std::string &filename)
{
    RECORD_CALL();
    return std::make_unique<ConjugationsCompiler>(filename.empty() ? getTempFileName() : filename);
}

ConjugationsCompiler::ConjugationsCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
    LOG_DEBUG("Opening the conjugated forms as {}\n", filename);
    base_ = Nihongo::CorpusBaseFactory::create(filename);
}

ConjugationsCompiler::~ConjugationsCompiler()
{
    RECORD_CALL();
    (void)std::remove(getSelfFileNameRef().c_str());
}
