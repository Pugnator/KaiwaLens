#include <chrono>
#include <memory>
#include <regex>
#include <format>

#include "wordnet_syn_dict_compiler.hpp"
#include <curl/curl.h>
#include "utils.hpp"
#include "dict_mgmt.hpp"
#include "dicts/unpacker.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "settings/manager.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace
{
const std::string DICT_NAME = "WORDNET_SYN";
}

std::string WordNetSynonymsCompiler::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool WordNetSynonymsCompiler::createTables()
{
    RECORD_CALL();
    if (!drop())
    {
        return false;
    }

    std::string createTablesQ;
    for (const TableName &table : {TableName::WordNetSynonyms})
    {
        std::string query = SQLBuilder::CreateTableQuery(table);
        createTablesQ += query + "\n";
    }
    LOG_DEBUG("Creating tables\n{}\n", createTablesQ);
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

UpdateResult WordNetSynonymsCompiler::compile(bool force)
{
    RECORD_CALL();
    LOG_DEBUG("Starting {}update of {}\n", force ? "forced " : "", DICT_NAME);
    auto dict = Settings::SettingsManager::get().getDictionarySettings(DICT_NAME);
    if (!force && !dict.enabled)
    {
        LOG_DEBUG("Dictionary {} is disabled\n", DICT_NAME);
        return UpdateResult::Disabled;
    }

    auto url = dict.urls[0];
    auto dictTime = dict.last_update;
    time_t serverTime = 0;
    LOG_DEBUG("Current dictionary's date: {}", dateText(dictTime));
    if (dictTime)
    {
        serverTime = urlGetDatetime(url);
        LOG_DEBUG("Server dictionary's date: {}", dateText(serverTime));
        // Up to date when our copy is at least as new as the server's. This
        // read "<=" — up to date when the SERVER is newer — which inverted
        // every decision: JMdict skipped a genuinely newer file while UniDic
        // re-downloaded half a gigabyte it already had, on every run.
        // serverTime == 0 means the HEAD request failed; treat an unknown
        // server date as "cannot tell" and update, rather than as epoch,
        // which would make everything look current for ever.
        if (!force && serverTime > 0 && dictTime >= serverTime)
        {
            LOG_DEBUG("Up to date\n");
            return UpdateResult::NoUpdateRequired;
        }
    }

    LOG_DEBUG("Opening the dictionary {} as {}\n", DICT_NAME, getSelfFileNameRef());
    base_ = Nihongo::CorpusBaseFactory::create(getSelfFileNameRef());
    if (!createTables())
    {
        return UpdateResult::SQLerror;
    }

    auto dict_file = downloadURL(url, getTempFileName(), true);
    if (dict_file.empty())
    {
        return UpdateResult::NetworkError;
    }

    SQLite::Transaction transaction(*base_->getDatabase());
    if (!parseDictionary(dict_file))
    {
        transaction.rollback();
        return UpdateResult::ParseError;
    }

    transaction.commit();
    (void)std::remove(dict_file.c_str());

    return UpdateResult::Success;
}

bool WordNetSynonymsCompiler::drop()
{
    RECORD_CALL();
    base_->dropTable(SQLBuilder::TableNameToString(TableName::WordNetSynonyms).c_str());
    return true;
}

bool WordNetSynonymsCompiler::parseDictionary(const std::string &filename)
{
    RECORD_CALL();
    LOG_DEBUG("Opening {0} for parsing\n", filename);
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    LOG_DEBUG("Loading the archive {}\n", filename);
    std::string unpackedFilename = filename + ".unpacked";
    try
    {
        if (auto extractor =
                std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::ZIP, filename);
            !extractor->extract("wnjpn-syn-database.1.0/jwn_synonyms.ver.1.0", unpackedFilename))
        {
            LOG_DEBUG("Could not extract file {}\n", filename);
            (void)std::remove(unpackedFilename.c_str());
            return false;
        }

        std::ifstream ifs(unpackedFilename);
        std::string synonyms((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
        LOG_DEBUG("Synonyms file size: {}\n", synonyms.size());
        std::istringstream iss(synonyms);
        std::string line;

        // Process each line
        while (std::getline(iss, line))
        {
            std::istringstream lineStream(line);
            std::string column;
            std::vector<std::string> columns;

            // Extract each column from the line
            while (std::getline(lineStream, column, '\t'))
            {
                columns.push_back(column);
            }

            // Check if we have exactly 4 columns
            if (columns.size() == 4)
            {
                SQLite::Statement stmt(
                    *base_->getDatabase(),
                    "INSERT INTO WordNetSynonyms (wordID, wordLemma, synonymID, synonymLemma) VALUES (?, ?, ?, ?);");
                stmt.bind(1, columns[0]);
                stmt.bind(2, columns[1]);
                stmt.bind(3, columns[2]);
                stmt.bind(4, columns[3]);
                stmt.exec();
            }
            else
            {
                LOG_DEBUG("Line {} has {} columns instead of 4\n", line, columns.size());
            }
        }
    }
    catch (const std::runtime_error &e) // NOSONAR — most specific type for this context
    {
        LOG_DEBUG("Decompression failed: {}\n", e.what());
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }

    (void)std::remove(unpackedFilename.c_str());
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    LOG_DEBUG("Operation took {0}s\n",
              std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    return true;
}

WordNetSynonymsCompiler::WordNetSynonymsCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

std::unique_ptr<WordNetSynonymsCompiler>
WordNetSynonymsCompiler::WordNetSynonymsCompilerPtr(const std::string &filename)
{
    RECORD_CALL();
    if (!filename.empty())
    {
        return std::make_unique<WordNetSynonymsCompiler>(filename);
    }

    LOG_DEBUG("Filename is empty, using temporary filename\n");
    auto temp = getTempFileName();
    return std::make_unique<WordNetSynonymsCompiler>(temp);
}

WordNetSynonymsCompiler::~WordNetSynonymsCompiler()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary WordNetSynonyms\n");
    (void)std::remove(getSelfFileNameRef().c_str());
}