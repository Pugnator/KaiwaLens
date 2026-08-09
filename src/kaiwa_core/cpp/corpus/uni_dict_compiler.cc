#include <chrono>
#include <memory>
#include <regex>
#include <format>
#include "rapidcsv.h"
#include "uni_dict_compiler.hpp"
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
const std::string DICT_NAME = "UNIDIC";
}

std::string UniDictCompiler::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool UniDictCompiler::createTables()
{
    RECORD_CALL();
    if (!drop())
    {
        return false;
    }

    std::string createTablesQ;
    for (const TableName &table : {TableName::UniDic})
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

UpdateResult UniDictCompiler::compile(bool force)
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
    LOG_DEBUG("Current dictionary's date: {}", ctime(&dictTime));
    if (dictTime)
    {
        serverTime = urlGetDatetime(url);
        LOG_DEBUG("Server dictionary's date: {}", ctime(&serverTime));
        if (!force && dictTime <= serverTime)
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
    std::remove(dict_file.c_str());

    return UpdateResult::Success;
}

bool UniDictCompiler::drop()
{
    RECORD_CALL();
    base_->dropTable(SQLBuilder::TableNameToString(TableName::UniDic).c_str());
    return true;
}

bool UniDictCompiler::parseDictionary(const std::string &filename)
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
            !extractor->extract("unidic-cwj-3.1.0/lex_3_1.csv", unpackedFilename))
        {
            LOG_DEBUG("Could not extract file {}\n", filename);
            std::remove(unpackedFilename.c_str());
            return false;
        }

        rapidcsv::Document doc(unpackedFilename, rapidcsv::LabelParams(-1, -1));
        size_t rows = doc.GetRowCount();
        size_t cols = doc.GetColumnCount();
        LOG_DEBUG("Rows: {0}, Cols: {1}\n", rows, cols);

        std::string ID;
        std::string surface;
        std::string left_id;
        std::string right_id;
        std::string cost;
        std::string POS1;
        std::string POS2;
        std::string POS3;
        std::string POS4;
        std::string conjugation_type;
        std::string conjugation_form;
        std::string lemma_reading;
        std::string lemma;
        std::string surface_form;
        std::string pronunciation_form;
        std::string surface_base;
        std::string pronunciation_base;
        std::string language_type;

        uint32_t lastLoggedProgress = 0;
        for (size_t i = 0; i < rows; i++)
        {
            if (uint32_t progress = (i * 100) / rows; progress - lastLoggedProgress >= 1)
            {
                LOG_DEBUG("Progress: {}%\n", progress);
                lastLoggedProgress = progress;
            }

            for (size_t j = 0; j < 18; j++)
            {
                std::string cell = doc.GetCell<std::string>(j, i);
                switch (j)
                {
                case 0:
                    surface = cell;
                    break;
                case 1:
                    left_id = cell;
                    break;
                case 2:
                    right_id = cell;
                    break;
                case 3:
                    cost = cell;
                    break;
                case 4:
                    POS1 = cell;
                    break;
                case 5:
                    POS2 = cell;
                    break;
                case 6:
                    POS3 = cell;
                    break;
                case 7:
                    POS4 = cell;
                    break;
                case 8:
                    conjugation_type = cell;
                    break;
                case 9:
                    conjugation_form = cell;
                    break;
                case 10:
                    lemma_reading = cell;
                    break;
                case 11:
                    lemma = cell;
                    break;
                case 12:
                    surface_form = cell;
                    break;
                case 13:
                    pronunciation_form = cell;
                    break;
                case 14:
                    surface_base = cell;
                    break;
                case 15:
                    pronunciation_base = cell;
                    break;
                case 16:
                    language_type = cell;
                    break;
                default:
                    break;
                }
            }

            SQLite::Statement stmt(
                *base_->getDatabase(),
                "INSERT INTO UniDic (surface, left_id, right_id, cost, POS1, POS2, POS3, POS4, conjugation_type, "
                "conjugation_form, lemma_reading, lemma, surface_form, pronunciation_form, "
                "surface_base, pronunciation_base, language_type) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
                "?, ?);");

            stmt.bind(1, surface);
            stmt.bind(2, left_id);
            stmt.bind(3, right_id);
            stmt.bind(4, cost);
            stmt.bind(5, POS1);
            stmt.bind(6, POS2);
            stmt.bind(7, POS3);
            stmt.bind(8, POS4);
            stmt.bind(9, conjugation_type);
            stmt.bind(10, conjugation_form);
            stmt.bind(11, lemma_reading);
            stmt.bind(12, lemma);
            stmt.bind(13, surface_form);
            stmt.bind(14, pronunciation_form);
            stmt.bind(15, surface_base);
            stmt.bind(16, pronunciation_base);
            stmt.bind(17, language_type);
            stmt.exec();
        }
    }
    catch (const std::runtime_error &e) // NOSONAR — most specific type for this context
    {
        LOG_DEBUG("Parsing failed: {}\n", e.what());
        std::remove(unpackedFilename.c_str());
        return false;
    }

    std::remove(unpackedFilename.c_str());
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    LOG_DEBUG("Operation took {0}s\n",
              std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    return true;
}

UniDictCompiler::UniDictCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

std::unique_ptr<UniDictCompiler> UniDictCompiler::UniDictCompilerPtr(const std::string &filename)
{
    RECORD_CALL();
    if (!filename.empty())
    {
        return std::make_unique<UniDictCompiler>(filename);
    }

    LOG_DEBUG("Filename is empty, using temporary filename\n");
    auto temp = getTempFileName();
    return std::make_unique<UniDictCompiler>(temp);
}

UniDictCompiler::~UniDictCompiler()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary UniDic\n");
    std::remove(getSelfFileNameRef().c_str());
}