#include <chrono>
#include <regex>
#include <format>

#include "tatoeba_dict_compiler.hpp"
#include <curl/curl.h>
#include "rapidcsv.h"
#include "utils.hpp"
#include "dict_mgmt.hpp"
#include <dicts/unpacker.hpp>
#include <SQLiteCpp/SQLiteCpp.h>
#include "settings/manager.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

bool TatoebaDictCompiler::parseJPNRUSLinks(const std::string &filename) const
{
    RECORD_CALL();
    LOG_DEBUG("Opening Links file {0} for parsing\n", filename);
    const std::string unpackedFilename = filename + ".unpacked";
    if (auto extractor =
            std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::Bz2, filename);
        !extractor->extract(unpackedFilename))
    {
        LOG_DEBUG("Could not extract file {}\n", filename);
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    rapidcsv::Document doc(unpackedFilename, rapidcsv::LabelParams(-1, -1), rapidcsv::SeparatorParams('\t'));

    uint32_t jpnID;
    uint32_t rusID;
    std::size_t totalNodes = doc.GetRowCount();

    std::size_t processedNodes = 0;
    std::size_t lastLoggedProgress = 0;

    for (std::size_t i = 0; i < totalNodes; i++)
    {
        if (DictManagement::cancelledDuringImport(i))
        {
            return false;
        }
        jpnID = doc.GetCell<uint32_t>(0, i);
        rusID = doc.GetCell<uint32_t>(1, i);
        try
        {
            SQLite::Statement stmt(*base_->getDatabase(),
                                   std::format("INSERT OR REPLACE INTO {}(JPNID, RUSID) VALUES (?, ?);",
                                               SQLBuilder::TableNameToString(TableName::TatoebaJPNRUSLinks)));
            stmt.bind(1, jpnID);
            stmt.bind(2, rusID);
            stmt.exec();
            stmt.reset();
        }
        catch (const SQLite::Exception &e)
        {
            LOG_EXCEPTION("SQL Exception", e);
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
    (void)std::remove(unpackedFilename.c_str());
    LOG_DEBUG("Operation took {0}s\n",
              std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    return true;
}

bool TatoebaDictCompiler::parseJPNENGLinks(const std::string &filename) const
{
    RECORD_CALL();
    LOG_DEBUG("Opening Links file {0} for parsing\n", filename);
    const std::string unpackedFilename = filename + ".unpacked";
    if (auto extractor =
            std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::Bz2, filename);
        !extractor->extract(unpackedFilename))
    {
        LOG_DEBUG("Could not extract file {}\n", filename);
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    rapidcsv::Document doc(unpackedFilename, rapidcsv::LabelParams(-1, -1), rapidcsv::SeparatorParams('\t'));
    uint32_t jpnID;
    uint32_t engID;

    std::size_t totalNodes = doc.GetRowCount();

    std::size_t processedNodes = 0;
    std::size_t lastLoggedProgress = 0;

    for (std::size_t i = 0; i < totalNodes; i++)
    {
        if (DictManagement::cancelledDuringImport(i))
        {
            return false;
        }
        jpnID = doc.GetCell<uint32_t>(0, i);
        engID = doc.GetCell<uint32_t>(1, i);
        try
        {
            SQLite::Statement stmt(*base_->getDatabase(),
                                   std::format("INSERT OR REPLACE INTO {}(JPNID, ENGID) VALUES (?, ?);",
                                               SQLBuilder::TableNameToString(TableName::TatoebaJPNENGLinks)));
            stmt.bind(1, jpnID);
            stmt.bind(2, engID);
            stmt.exec();
            stmt.reset();
        }
        catch (const SQLite::Exception &e)
        {
            LOG_EXCEPTION("SQL Exception", e);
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
    (void)std::remove(unpackedFilename.c_str());
    LOG_DEBUG("Operation took {0}s\n",
              std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    return true;
}