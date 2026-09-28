#include <chrono>
#include <regex>
#include <format>
#include <iostream>
#include <memory>
#include <fstream>
#include <vector>

#include "tatoeba_audio_compiler.hpp"
#include <curl/curl.h>
#include "rapidcsv.h"
#include "utils.hpp"
#include "dict_mgmt.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "settings/manager.hpp"
#include <dicts/unpacker.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace
{
const std::string DICT_NAME = "TATOEBA_AUDIO";
}

std::string TatoebaAudioCompiler::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool TatoebaAudioCompiler::createTables()
{
    RECORD_CALL();
    if (!drop())
    {
        return false;
    }

    std::string createTablesQ;
    for (const TableName &table : {TableName::TatoebaAudio})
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

UpdateResult TatoebaAudioCompiler::compile(bool force)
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
    if (!dictTime)
    {
        serverTime = urlGetDatetime(url);
    }

    dict.last_update = serverTime;
    return Settings::SettingsManager::get().setDictionarySettings(DICT_NAME, dict) ? UpdateResult::Success
                                                                                   : UpdateResult::Error;
}

bool TatoebaAudioCompiler::drop()
{
    RECORD_CALL();
    base_->dropTable(SQLBuilder::TableNameToString(TableName::TatoebaAudio).c_str());
    return true;
}

bool TatoebaAudioCompiler::parseDictionary(const std::string &filename)
{
    RECORD_CALL();
    LOG_DEBUG("Opening {0} for parsing\n", filename);
    const std::string unpackedFilename = filename + ".unpacked";
    if (auto extractor =
            std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::Bz2, filename);
        !extractor->extract(unpackedFilename))
    {
        LOG_DEBUG("Could not extract file {}\n", filename);
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }
    // Fields and structure
    // Sentence id [tab] Audio id [tab] Username [tab] License [tab] Attribution URL
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    uint32_t tatoebaID;
    uint32_t audIDX;
    std::string author;
    std::string license;
    std::string authorLink;
    rapidcsv::Document doc(unpackedFilename, rapidcsv::LabelParams(-1, -1), rapidcsv::SeparatorParams('\t'));
    std::size_t totalNodes = doc.GetRowCount();
    std::size_t processedNodes = 0;
    std::size_t lastLoggedProgress = 0;
    std::vector<uint32_t> ids;

    for (std::size_t i = 0; i < totalNodes; i++)
    {
        tatoebaID = doc.GetCell<uint32_t>(0, i);
        audIDX = doc.GetCell<uint32_t>(1, i);
        author = doc.GetCell<std::string>(2, i);
        license = doc.GetCell<std::string>(3, i);
        authorLink = doc.GetCell<std::string>(4, i);

        try
        {
            SQLite::Statement stmt(
                *base_->getDatabase(),
                std::format("INSERT OR REPLACE INTO {}(ID,AudioID,Author,License,AuthorLink) VALUES (?,?,?,?,?);",
                            SQLBuilder::TableNameToString(TableName::TatoebaAudio)));
            stmt.bind(1, tatoebaID);
            stmt.bind(2, audIDX);
            stmt.bind(3, author);
            stmt.bind(4, license);
            stmt.bind(5, authorLink);
            ids.push_back(tatoebaID);
            stmt.exec();
        }
        catch (const SQLite::Exception &e)
        {
            LOG_EXCEPTION("Exception", e);
            break;
        }
        processedNodes++;

        std::size_t progress = (processedNodes * 100) / totalNodes;

        if (progress - lastLoggedProgress >= 1)
        {
            LOG_DEBUG("Progress: {}%\n", progress);
            lastLoggedProgress = progress;
        }
    }

    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    LOG_DEBUG("Operation took {0}s\n",
              std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    (void)std::remove(unpackedFilename.c_str());
    return true;
}

TatoebaAudioCompiler::TatoebaAudioCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

std::unique_ptr<TatoebaAudioCompiler> TatoebaAudioCompiler::TatoebaAudioCompilerPtr(const std::string &filename)
{
    RECORD_CALL();
    if (!filename.empty())
    {
        return std::make_unique<TatoebaAudioCompiler>(filename);
    }

    LOG_DEBUG("Filename is empty, using temporary filename\n");
    auto temp = getTempFileName();
    return std::make_unique<TatoebaAudioCompiler>(temp);
}

TatoebaAudioCompiler::~TatoebaAudioCompiler()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary Tatoeba Audio\n");
    (void)std::remove(getSelfFileNameRef().c_str());
}