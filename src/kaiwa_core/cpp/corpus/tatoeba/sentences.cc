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

bool TatoebaDictCompiler::parseSentences(const std::string &filename, TableName tableName) const
{
    RECORD_CALL();
    LOG_DEBUG("Opening Sentence file {0} for parsing\n", filename);
    const std::string unpackedFilename = filename + ".unpacked";
    if (auto extractor =
            std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::Bz2, filename);
        !extractor->extract(unpackedFilename))
    {
        LOG_DEBUG("Could not extract file {}\n", filename);
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }

    LOG_DEBUG("Parsing Sentence file {0}\n", unpackedFilename);
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();

    rapidcsv::Document doc(unpackedFilename, rapidcsv::LabelParams(-1, -1), rapidcsv::SeparatorParams('\t'));
    uint32_t tatoebaID;
    std::string langTag;
    std::string JPtext;
    size_t rows = doc.GetRowCount();
    size_t cols = doc.GetColumnCount();
    std::size_t totalNodes = rows;
    LOG_DEBUG("Rows: {0}, Cols: {1}\n", rows, cols);

    std::size_t processedNodes = 0;
    std::size_t lastLoggedProgress = 0;

    for (std::size_t i = 0; i < rows; i++)
    {
        if (DictManagement::cancelledDuringImport(i))
        {
            return false;
        }
        tatoebaID = doc.GetCell<uint32_t>(0, i);
        langTag = doc.GetCell<std::string>(1, i);
        JPtext = doc.GetCell<std::string>(2, i);

        try
        {
            SQLite::Statement stmt(*base_->getDatabase(),
                                   std::format("INSERT OR REPLACE INTO {}(ID, example) VALUES (?, ?);",
                                               SQLBuilder::TableNameToString(tableName)));
            stmt.bind(1, tatoebaID);
            stmt.bind(2, JPtext);
            stmt.exec();
            stmt.reset();
        }
        catch (const SQLite::Exception &e)
        {
            LOG_EXCEPTION("SQL Exception", e);
            (void)std::remove(unpackedFilename.c_str());
            return false;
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