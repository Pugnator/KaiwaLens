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

bool TatoebaDictCompiler::parseTranscriptions(const std::string &filename) const
{
    RECORD_CALL();
    LOG_DEBUG("Opening Transcriptions file {0} for parsing\n", filename);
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
    uint32_t tatoebaID;
    std::string langTag;
    std::string scriptName;
    std::string username;
    std::string transcription;

    std::size_t totalNodes = doc.GetRowCount();

    std::size_t processedNodes = 0;
    std::size_t lastLoggedProgress = 0;

    for (std::size_t i = 0; i < totalNodes; i++)
    {
        if (DictManagement::cancelledDuringImport(i))
        {
            return false;
        }
        tatoebaID = doc.GetCell<uint32_t>(0, i);
        langTag = doc.GetCell<std::string>(1, i);
        scriptName = doc.GetCell<std::string>(2, i);
        username = doc.GetCell<std::string>(3, i);
        transcription = doc.GetCell<std::string>(4, i);

        try
        {
            SQLite::Statement stmt(*base_->getDatabase(),
                                   std::format("INSERT OR REPLACE INTO {}(TatoebaID, transcription) VALUES (?, ?);",
                                               SQLBuilder::TableNameToString(TableName::TatoebaTranscriptions)));
            stmt.bind(1, tatoebaID);
            stmt.bind(2, transcription);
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