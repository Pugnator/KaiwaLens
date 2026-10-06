#include "jlpt_dict_compiler.hh"
#include "dict_mgmt.hh"
#include <cstdint>
#include <format>
#include <memory>
#include <chrono>
#include <utils.hh>
#include <SQLiteCpp/SQLiteCpp.h>
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <ranges>

#define INCBIN_PREFIX kaiwa_
#include "incbin.h"

INCBIN(DictN1, "dicts/jlpt/n1.csv");
INCBIN(DictN2, "dicts/jlpt/n2.csv");
INCBIN(DictN3, "dicts/jlpt/n3.csv");
INCBIN(DictN4, "dicts/jlpt/n4.csv");
INCBIN(DictN5, "dicts/jlpt/n5.csv");

namespace
{
std::string trim(const std::string &str)
{
    auto is_not_space = [](uint8_t ch) { return !std::isspace(ch); };

    auto start = std::ranges::find_if(str, is_not_space);
    auto end = std::ranges::find_if(std::ranges::reverse_view(str), is_not_space).base();

    if (start >= end)
    { // Check if the entire string is whitespace
        return "";
    }

    return std::string(start, end);
}
} // namespace

bool JlptDictCompiler::createTables()
{
    RECORD_CALL();
    if (!drop())
    {
        return false;
    }

    std::string createTablesQ;
    for (const TableName &table : {TableName::JLPT})
    {
        std::string query = SQLBuilder::CreateTableQuery(table);
        createTablesQ += query + "\n";
    }
    LOG_DEBUG("Creating tables\r\n{}\n", createTablesQ);
    try
    {
        base_->getDatabase()->exec(createTablesQ);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
    return true;
}

bool JlptDictCompiler::drop()
{
    RECORD_CALL();
    LOG_DEBUG("Removing JLPT\n");
    base_->dropTable(SQLBuilder::TableNameToString(TableName::JLPT).c_str());
    return true;
}

// The lists are compiled in, so there is nothing newer to download and every
// compile is a full one: force changes nothing.
UpdateResult JlptDictCompiler::compile(bool /*force*/)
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

void JlptDictCompiler::processJLPTlevel(uint32_t level) const
{
    RECORD_CALL();
    LOG_DEBUG("preparing JLPT{0} records\n", level);

    const uint8_t *start = nullptr;
    size_t size = 0;

    switch (level)
    {
    case 1:
        start = kaiwa_DictN1Data;
        size = kaiwa_DictN1Size;
        break;
    case 2:
        start = kaiwa_DictN2Data;
        size = kaiwa_DictN2Size;
        break;
    case 3:
        start = kaiwa_DictN3Data;
        size = kaiwa_DictN3Size;
        break;
    case 4:
        start = kaiwa_DictN4Data;
        size = kaiwa_DictN4Size;
        break;
    case 5:
        start = kaiwa_DictN5Data;
        size = kaiwa_DictN5Size;
        break;
    default:
        return;
    }

    std::string jlptDict(reinterpret_cast<const char *>(start), size);

    std::istringstream inputStream(jlptDict);
    std::string word;

    while (std::getline(inputStream, word))
    {
        if (word.empty())
        {
            continue;
        }

        try
        {
            SQLite::Statement query(*base_->getDatabase(),
                                    std::format("INSERT OR REPLACE INTO {}(level, word) VALUES (?, ?);",
                                                SQLBuilder::TableNameToString(TableName::JLPT)));
            query.bind(1, level);
            query.bind(2, trim(word));
            query.exec();
        }
        catch (const SQLite::Exception &e)
        {
            LOG_EXCEPTION("Exception", e);
            break;
        }
    }
}

bool JlptDictCompiler::parseDictionary(const std::string & /*filename*/)
{
    RECORD_CALL();
    for (uint32_t level = 1; level < 6; level++)
    {
        processJLPTlevel(level);
    }

    return true;
}

std::unique_ptr<JlptDictCompiler> JlptDictCompiler::JlptCompilerPtr(const std::string &filename)
{
    RECORD_CALL();
    if (!filename.empty())
    {
        return std::make_unique<JlptDictCompiler>(filename);
    }
    LOG_DEBUG("Filename is empty, using temporary filename\n");
    auto temp = getTempFileName();
    return std::make_unique<JlptDictCompiler>(temp);
}

JlptDictCompiler::JlptDictCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
    LOG_DEBUG("Opening the dictionary JLPT as {}\n", filename);
    base_ = Nihongo::CorpusBaseFactory::create(filename);
}

JlptDictCompiler::~JlptDictCompiler()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary JLPT\n");
    (void)std::remove(getSelfFileNameRef().c_str());
}