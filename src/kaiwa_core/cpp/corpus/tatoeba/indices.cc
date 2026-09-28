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

namespace
{
struct WordIndex
{
    // as it appears in the dictionary. Even if the word is usually written in kana, the kanji form must be used if it
    // is available.
    std::string headword;
    // the reading of the word in kana, or the numerical sequence number of the appropriate entry in the JMdict
    // dictionary in the format "#nnnnnnnn".
    std::string reading;
    // the sense number of the appropriate entry in the JMdict dictionary
    std::string senseNumber;
    // the word form, as the word appears in the example sentence, in kana or kanji.
    std::string wordForm;
    // whether the example is considered a good example of the usage of the word.
    bool isGoodExample = false;
};

WordIndex parseSingleIndex(const std::string &index)
{
    WordIndex wi;
    std::regex indexRegex(R"(([^ ()\[\]{}~]+)(\(([^)#]*|#[0-9]+)\))?(\[([0-9]{2})\])?(\{([^}]*)\})?(~)?)");
    if (std::smatch match; std::regex_search(index, match, indexRegex))
    {
        wi.headword = match[1];
        // Remove '#' if it exists in the reading.
        if (match[3].matched)
        {
            std::string reading = match[3].str();
            if (!reading.empty() && reading.front() == '#')
            {
                reading.erase(0, 1);
            }
            wi.reading = std::move(reading);
        }
        else
        {
            wi.reading = "";
        }
        // Exclude the brackets from the sense number.
        wi.senseNumber = match[5].matched ? match[5].str() : "";
        wi.wordForm = match[7].matched ? match[7].str() : "";
        wi.isGoodExample = match[8].matched;
    }

    return wi;
}
} // namespace

//    Sentence id [tab] Meaning id [tab] Text
bool TatoebaDictCompiler::parseIndices(const std::string &filename) const
{
    RECORD_CALL();
    LOG_DEBUG("Opening Indices file {0} for parsing\n", filename);
    const std::string unpackedFilename = filename + ".unpacked";
    if (auto extractor =
            std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::TarBz2, filename);
        !extractor->extract("jpn_indices.csv", unpackedFilename))
    {
        LOG_DEBUG("Could not extract file {}\n", filename);
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();

    rapidcsv::Document doc(unpackedFilename, rapidcsv::LabelParams(-1, -1), rapidcsv::SeparatorParams('\t'));
    int32_t sentenceID;
    std::string indicesTXT;

    size_t rows = doc.GetRowCount();

    std::size_t totalNodes = rows;
    std::size_t processedNodes = 0;
    std::size_t lastLoggedProgress = 0;

    for (std::size_t i = 0; i < rows; i++)
    {
        if (DictManagement::cancelledDuringImport(i))
        {
            return false;
        }
        sentenceID = doc.GetCell<int32_t>(0, i);
        indicesTXT = doc.GetCell<std::string>(2, i);

        try
        {
            for (auto const &indice : splitString(indicesTXT, ' '))
            {
                auto wordIndice = parseSingleIndex(indice);
                SQLite::Statement indiceStmt(*base_->getDatabase(),
                                             std::format("INSERT OR REPLACE INTO {}(TatoebaID, plain_form, reading, "
                                                         "sense, as_written, good_example) VALUES (?, ?, ?, ?, ?, ?);",
                                                         SQLBuilder::TableNameToString(TableName::TatoebaIndices)));
                indiceStmt.bind(1, sentenceID);
                indiceStmt.bind(2, wordIndice.headword);
                indiceStmt.bind(3, wordIndice.reading);
                indiceStmt.bind(4, wordIndice.senseNumber);
                indiceStmt.bind(5, wordIndice.wordForm);
                indiceStmt.bind(6, wordIndice.isGoodExample);
                indiceStmt.exec();
                indiceStmt.reset();
            }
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