#include <chrono>
#include <regex>
#include <format>

#include "tatoeba_dict_compiler.hpp"
#include <curl/curl.h>

#include "utils.hpp"
#include "dict_mgmt.hpp"
#include <dicts/unpacker.hpp>
#include <SQLiteCpp/SQLiteCpp.h>
#include "settings/manager.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace
{
const std::string DICT_NAME = "TATOEBA";
}

std::string TatoebaDictCompiler::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool TatoebaDictCompiler::postProcess() const
{
    RECORD_CALL();
    return true;
}

UpdateResult TatoebaDictCompiler::compile(bool force)
{
    RECORD_CALL();
    LOG_DEBUG("Starting {}update of {}\n", force ? "forced " : "", DICT_NAME);
    auto dict = Settings::SettingsManager::get().getDictionarySettings(DICT_NAME);
    if (dict.urls.size() < 7)
    {
        LOG_DEBUG("Dictionary {} is not configured properly\n", DICT_NAME);
        return UpdateResult::Error;
    }

    if (!force && !dict.enabled)
    {
        LOG_DEBUG("Dictionary {} is disabled\n", DICT_NAME);
        return UpdateResult::Disabled;
    }

    auto jpnSentencesURL = dict.urls[0];
    auto transcriptionsURL = dict.urls[1];
    auto indicesURL = dict.urls[2];
    auto rusSentencesURL = dict.urls[3];
    auto engSentencesURL = dict.urls[4];
    auto jpnEngLinksURL = dict.urls[5];
    auto jpnRusLinksURL = dict.urls[6];

    auto dictTime = dict.last_update;
    LOG_DEBUG("Current dictionary's date: {}", dateText(dictTime));
    if (dictTime)
    {
        const time_t serverTime = urlGetDatetime(jpnSentencesURL);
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

    auto jpnSentencesFile = downloadURL(jpnSentencesURL, getTempFileName(), true);
    if (jpnSentencesFile.empty())
    {
        LOG_DEBUG("Could not download file {}\n", jpnSentencesURL);
        return UpdateResult::NetworkError;
    }

    auto engSentencesFile = downloadURL(engSentencesURL, getTempFileName(), true);
    if (engSentencesFile.empty())
    {
        LOG_DEBUG("Could not download file {}\n", engSentencesURL);
        return UpdateResult::NetworkError;
    }

    auto rusSentencesFile = downloadURL(rusSentencesURL, getTempFileName(), true);
    if (rusSentencesFile.empty())
    {
        LOG_DEBUG("Could not download file {}\n", rusSentencesURL);
        return UpdateResult::NetworkError;
    }

    auto transcriptionsFile = downloadURL(transcriptionsURL, getTempFileName(), true);
    if (transcriptionsFile.empty())
    {
        LOG_DEBUG("Could not download file {}\n", transcriptionsURL);
        return UpdateResult::NetworkError;
    }

    auto indicesFile = downloadURL(indicesURL, getTempFileName(), true);
    if (indicesFile.empty())
    {
        LOG_DEBUG("Could not download file {}\n", indicesURL);
        return UpdateResult::NetworkError;
    }

    auto japRusLinksFile = downloadURL(jpnRusLinksURL, getTempFileName(), true);
    if (japRusLinksFile.empty())
    {
        LOG_DEBUG("Could not download file {}\n", jpnRusLinksURL);
        return UpdateResult::NetworkError;
    }

    auto engJapLinksFile = downloadURL(jpnEngLinksURL, getTempFileName(), true);
    if (engJapLinksFile.empty())
    {
        LOG_DEBUG("Could not download file {}\n", jpnEngLinksURL);
        return UpdateResult::NetworkError;
    }

    SQLite::Transaction transaction(*base_->getDatabase());

    if (!parseSentences(jpnSentencesFile, TableName::TatoebaJPNExamples))
    {
        return UpdateResult::ParseError;
    }

    if (!parseSentences(engSentencesFile, TableName::TatoebaENGExamples))
    {
        return UpdateResult::ParseError;
    }

    if (!parseSentences(rusSentencesFile, TableName::TatoebaRUSExamples))
    {
        return UpdateResult::ParseError;
    }

    if (!parseJPNRUSLinks(japRusLinksFile))
    {
        return UpdateResult::ParseError;
    }

    if (!parseJPNENGLinks(engJapLinksFile))
    {
        return UpdateResult::ParseError;
    }

    if (!parseTranscriptions(transcriptionsFile))
    {
        return UpdateResult::ParseError;
    }

    if (!parseIndices(indicesFile))
    {
        return UpdateResult::ParseError;
    }

    transaction.commit();
    (void)std::remove(jpnSentencesFile.c_str());
    (void)std::remove(engSentencesFile.c_str());
    (void)std::remove(rusSentencesFile.c_str());
    (void)std::remove(japRusLinksFile.c_str());
    (void)std::remove(engJapLinksFile.c_str());
    (void)std::remove(transcriptionsFile.c_str());
    (void)std::remove(indicesFile.c_str());

    return UpdateResult::Success;
}