#include "base_dict_compiler.hpp"
#include "dict_mgmt.hpp"
#include <curl/curl.h>
#include "logger/log.hpp"
#include <chrono>
#include <thread>
#include "metrics/profiler.hpp"
#include <filesystem>
#include <map>
#include <sstream>
#include <cstdlib>

namespace
{
/**
 * @brief Set CURLOPT_CAINFO to the best available CA bundle path.
 *
 * Priority:
 *   1. CURL_CA_BUNDLE environment variable (user-set override)
 *   2. Well-known MSYS2/UCRT64 bundle (Windows OpenSSL builds)
 *   3. Other common MSYS2 variants
 * If none found, leaves curl to use its compiled-in default (may fail).
 */
void applyCaBundle(CURL *handle)
{
#ifdef _WIN32
    static const char *const kCandidates[] = {
        "C:/msys64/ucrt64/etc/ssl/certs/ca-bundle.crt",
        "C:/msys64/mingw64/etc/ssl/certs/ca-bundle.crt",
        "C:/msys64/usr/ssl/certs/ca-bundle.crt",
    };

    // 1. Env override
    if (const char *env = std::getenv("CURL_CA_BUNDLE"); env && env[0])
    {
        LOG_DEBUG("Using CA bundle from CURL_CA_BUNDLE env: {}\n", env);
        curl_easy_setopt(handle, CURLOPT_CAINFO, env);
        return;
    }
    // 2. Well-known paths
    for (const char *path : kCandidates)
    {
        if (std::filesystem::exists(path))
        {
            LOG_DEBUG("Using CA bundle: {}\n", path);
            curl_easy_setopt(handle, CURLOPT_CAINFO, path);
            return;
        }
    }
    LOG_DEBUG("No CA bundle found — SSL peer verification may fail on this system.\n");
#endif
    (void)handle;
}
} // namespace

void sleepMs(int milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

size_t BaseDictCompiler::downloadCallback(void const *ptr, size_t size, size_t nmemb, void *stream)
{
    if (!stream)
    {
        return size * nmemb;
    }
    size_t written = fwrite(ptr, size, nmemb, static_cast<FILE *>(stream));
    return written;
}

std::vector<std::string> BaseDictCompiler::splitString(const std::string &s, char delim) const
{
    RECORD_CALL();
    std::stringstream ss(s);
    std::string item;
    std::vector<std::string> elems;
    while (std::getline(ss, item, delim))
    {
        elems.push_back(std::move(item));
    }
    return elems;
}

namespace
{
/** curl progress hook whose only job is to abort on cancel.
 *
 *  Cancellation used to be read once per DICTIONARY, between steps, so
 *  pressing Cancel during KanjiVG's download did nothing until the whole
 *  file had arrived - and with Tatoeba that is minutes. The UI switched to
 *  "Cancelling..." immediately and then sat there, which is
 *  indistinguishable from a hang.
 *
 *  A non-zero return aborts the transfer with CURLE_ABORTED_BY_CALLBACK.
 */
extern "C" int abortOnCancel(void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    return DictManagement::isUpdateCancelled() ? 1 : 0;
}

/// Back-off sleep that wakes up to notice a cancel. The retry ladder waits
/// 5s, 10s, 15s, 20s between attempts; sleeping through that flag is the
/// other half of an unresponsive Cancel.
void cancellableSleepMs(int totalMs)
{
    constexpr int kSliceMs = 100;
    for (int elapsed = 0; elapsed < totalMs; elapsed += kSliceMs)
    {
        if (DictManagement::isUpdateCancelled())
        {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(kSliceMs));
    }
}
} // namespace

time_t BaseDictCompiler::urlGetDatetime(const std::string &url) const
{
    RECORD_CALL();
    curl_global_init(CURL_GLOBAL_ALL);
    CURL *curl_handle = curl_easy_init();
    curl_easy_setopt(curl_handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl_handle, CURLOPT_NOPROGRESS, 1L);
    curl_easy_setopt(curl_handle, CURLOPT_VERBOSE, 0L);

    // Set HEAD request - this is the key change
    curl_easy_setopt(curl_handle, CURLOPT_NOBODY, 1L);

    curl_easy_setopt(curl_handle, CURLOPT_FILETIME, 1L);
    curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl_handle, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
    applyCaBundle(curl_handle);
    char errbuf[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl_handle, CURLOPT_ERRORBUFFER, errbuf);
    time_t filetime = 0;

    if (CURLcode retcode = curl_easy_perform(curl_handle); retcode != CURLE_OK)
    {
        LOG_DEBUG("CURL error: {} ({})\n", (uint32_t)retcode, errbuf[0] ? errbuf : curl_easy_strerror(retcode));
    }
    else if (errbuf[0])
    {
        LOG_DEBUG("CURL error: {0}\n", errbuf);
    }
    else
    {
        curl_easy_getinfo(curl_handle, CURLINFO_FILETIME, &filetime);
    }
    curl_easy_cleanup(curl_handle);
    curl_global_cleanup();
    return filetime;
}

std::string BaseDictCompiler::downloadURL(const std::string &url, const std::string &targetFilename, bool force) const
{
    RECORD_CALL();
    if (targetFilename.empty())
    {
        LOG_DEBUG("Target file for downloading is empty.\n");
        return std::string();
    }

    if (!force && std::filesystem::exists(targetFilename))
    {
        LOG_DEBUG("Target file {} already exists and no force flag was specified\n", targetFilename);
        return targetFilename;
    }

    if (static bool curlInitialized = false; !curlInitialized)
    {
        curl_global_init(CURL_GLOBAL_ALL);
        curlInitialized = true;
    }

    CURL *curl_handle = curl_easy_init();
    curl_easy_setopt(curl_handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl_handle, CURLOPT_VERBOSE, 0L);
    // Progress reporting stays off; the callback exists purely so a cancel
    // can interrupt a transfer in flight (#360 review).
    curl_easy_setopt(curl_handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl_handle, CURLOPT_XFERINFOFUNCTION, &abortOnCancel);
    curl_easy_setopt(curl_handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, &downloadCallback);
    curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl_handle, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
    applyCaBundle(curl_handle);

    curl_easy_setopt(curl_handle, CURLOPT_FAILONERROR, true);
    curl_easy_setopt(curl_handle, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl_handle, CURLOPT_TIMEOUT, 600L);

    char errbuf[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl_handle, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl_handle, CURLOPT_USERAGENT, "Mozilla/5.0...");

    LOG_DEBUG("Downloading {} to {}\n", url, targetFilename);
    errno = 0;
    FILE *targetFile;

#ifdef _WIN32
    if (int fileErr = fopen_s(&targetFile, targetFilename.c_str(), "wb"); fileErr != 0)
    {
        LOG_DEBUG("Error occurred while opening file: {} ({})\n", targetFilename, strerror(errno));
        return std::string();
    }

    if (targetFile == nullptr)
    {
        LOG_DEBUG("Error occurred while opening file: {} ({})\n", targetFilename, strerror(errno));
        return std::string();
    }
#else
    targetFile = fopen(targetFilename.c_str(), "wb");
    if (targetFile == nullptr)
    {
        LOG_DEBUG("Error occurred while opening file: {} ({})\n", targetFilename, errno);
        return std::string();
    }
#endif

    curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, targetFile);
    const int max_attempts = 5;
    CURLcode retcode = CURLE_FAILED_INIT;

    for (int i = 1; i <= max_attempts; i++)
    {
        if (DictManagement::isUpdateCancelled())
        {
            LOG_DEBUG("Download of {} cancelled before attempt {}\n", url, i);
            retcode = CURLE_ABORTED_BY_CALLBACK;
            break;
        }
        retcode = curl_easy_perform(curl_handle);
        if (retcode == CURLE_ABORTED_BY_CALLBACK)
        {
            LOG_DEBUG("Download of {} aborted by cancel\n", url);
            break;
        }
        long response_code = 0;
        curl_easy_getinfo(curl_handle, CURLINFO_RESPONSE_CODE, &response_code);
        LOG_DEBUG("HTTP Response Code: {}\n", response_code);
        if (retcode == CURLE_OK)
        {
            break;
        }
        LOG_DEBUG("CURL error: {} ({})\n", (uint32_t)retcode, errbuf[0] ? errbuf : curl_easy_strerror(retcode));
        cancellableSleepMs(5000 * i);
        LOG_DEBUG("Retrying download... Attempt {}/{}\n", i, max_attempts);
    }

    if (CURLE_OK != retcode)
    {
        LOG_DEBUG("CURL error: {0}\n", errbuf);
    }
    fclose(targetFile);

    curl_easy_cleanup(curl_handle);
    return CURLE_OK == retcode ? targetFilename : std::string();
}

std::string BaseDictCompiler::quoteEscape(std::string const &line) const
{
    RECORD_CALL();
    std::string escaped;
    escaped.reserve(line.size() * 2);
    for (const char &c : line)
    {
        if ('\'' == c)
        {
            escaped += '\'';
        }
        else if ('\\' == c)
        {
            escaped += '\\';
        }
        escaped += c;
    }
    return escaped;
}

std::string BaseDictCompiler::readFile(std::string const &filename) const
{
    std::ifstream stream(filename, std::ios_base::in | std::ios_base::binary);
    if (!stream.is_open())
    {
        throw corpus_file_open_error("could not open: '" + filename + "'");
    }
    std::string data((std::istreambuf_iterator<char>(stream.rdbuf())), std::istreambuf_iterator<char>());
    stream.close();
    return data;
}

const std::map<TableName, std::string> tableNames = {
    {TableName::GlobalEvents, "GlobalEvents"},
    {TableName::KanjiElement, "KanjiElement"},
    {TableName::ReadElement, "ReadElement"},
    {TableName::SenseElement, "SenseElement"},
    {TableName::POS, "POS"},
    {TableName::GLOSS, "GLOSS"},
    {TableName::MISC, "MISC"},
    {TableName::KanjiDict, "KanjiDict"},
    {TableName::KanjiDictMeaning, "KanjiDictMeaning"},
    {TableName::KanjiDictNanori, "KanjiDictNanori"},
    {TableName::KanjiDictOn, "KanjiDictOn"},
    {TableName::KanjiDictKun, "KanjiDictKun"},
    {TableName::KanjiVG, "KanjiVG"},
    {TableName::KanjiVG_group, "KanjiVG_group"},
    {TableName::KanjiVG_stroke, "KanjiVG_stroke"},
    {TableName::TatoebaJPNExamples, "TatoebaJPNExamples"},
    {TableName::TatoebaRUSExamples, "TatoebaRUSExamples"},
    {TableName::TatoebaENGExamples, "TatoebaENGExamples"},
    {TableName::TatoebaJPNRUSLinks, "TatoebaJPNRUSLinks"},
    {TableName::TatoebaJPNENGLinks, "TatoebaJPNENGLinks"},
    {TableName::TatoebaTranscriptions, "TatoebaTranscriptions"},
    {TableName::TatoebaIndices, "TatoebaIndices"},
    {TableName::TatoebaAudio, "TatoebaAudio"},
    {TableName::UniDic, "UniDic"},
    {TableName::JLPT, "JLPT"},
    {TableName::WordNetSynonyms, "WordNetSynonyms"},
};

const std::map<TableName, std::map<ColumnKey, std::string>> SQLBuilder::tableColumnNames = {
    {TableName::KanjiElement,
     {{KanjiElementColumn::ID, "ID"},
      {KanjiElementColumn::entry_id, "entry_id"},
      {KanjiElementColumn::keb, "keb"},
      {KanjiElementColumn::ke_inf, "ke_inf"},
      {KanjiElementColumn::ke_pri, "ke_pri"}}},
    {TableName::ReadElement,
     {{ReadElementColumn::ID, "ID"},
      {ReadElementColumn::entry_id, "entry_id"},
      {ReadElementColumn::reb, "reb"},
      {ReadElementColumn::re_nokanji, "re_nokanji"},
      {ReadElementColumn::re_restr, "re_restr"},
      {ReadElementColumn::re_inf, "re_inf"},
      {ReadElementColumn::re_pri, "re_pri"}}},
    {TableName::SenseElement,
     {{SenseElementColumn::ID, "ID"},
      {SenseElementColumn::entry_id, "entry_id"},
      {SenseElementColumn::stagk, "stagk"},
      {SenseElementColumn::stagr, "stagr"},
      {SenseElementColumn::xref, "xref"},
      {SenseElementColumn::ant, "ant"},
      {SenseElementColumn::field, "field"},
      {SenseElementColumn::s_inf, "s_inf"},
      {SenseElementColumn::lsource, "lsource"},
      {SenseElementColumn::ls_lang, "ls_lang"},
      {SenseElementColumn::ls_wasei, "ls_wasei"},
      {SenseElementColumn::ls_type, "ls_type"},
      {SenseElementColumn::dial, "dial"}}},
    {TableName::POS, {{POSColumn::ID, "ID"}, {POSColumn::entry_id, "entry_id"}, {POSColumn::pos, "pos"}}},
    {TableName::GLOSS,
     {{GLOSSColumn::ID, "ID"},
      {GLOSSColumn::entry_id, "entry_id"},
      {GLOSSColumn::gloss, "gloss"},
      {GLOSSColumn::g_lang, "g_lang"},
      {GLOSSColumn::g_gend, "g_gend"},
      {GLOSSColumn::g_type, "g_type"}}},
    {TableName::MISC, {{MISCColumn::ID, "ID"}, {MISCColumn::entry_id, "entry_id"}, {MISCColumn::misc, "misc"}}},
    {TableName::KanjiDict,
     {{KanjiDictColumn::ID, "ID"},
      {KanjiDictColumn::literal, "literal"},
      {KanjiDictColumn::rad_value, "rad_value"},
      {KanjiDictColumn::cp_value, "cp_value"},
      {KanjiDictColumn::jlpt, "jlpt"},
      {KanjiDictColumn::freq, "freq"},
      {KanjiDictColumn::stroke_count, "stroke_count"},
      {KanjiDictColumn::grade, "grade"}}},
    {TableName::KanjiDictMeaning,
     {{KanjiDictMeaningColumn::ID, "ID"},
      {KanjiDictMeaningColumn::translation, "translation"},
      {KanjiDictMeaningColumn::m_lang, "m_lang"},
      {KanjiDictMeaningColumn::kanjiID, "kanjiID"}}},
    {TableName::KanjiDictNanori,
     {{KanjiDictNanoriColumn::ID, "ID"},
      {KanjiDictNanoriColumn::read, "read"},
      {KanjiDictNanoriColumn::kanjiID, "kanjiID"}}},
    {TableName::KanjiDictOn,
     {{KanjiDictOnColumn::ID, "ID"}, {KanjiDictOnColumn::read, "read"}, {KanjiDictOnColumn::kanjiID, "kanjiID"}}},
    {TableName::KanjiDictKun,
     {{KanjiDictKunColumn::ID, "ID"}, {KanjiDictKunColumn::read, "read"}, {KanjiDictKunColumn::kanjiID, "kanjiID"}}},
    {TableName::GlobalEvents,
     {{GlobalEventsColumn::ID, "ID"},
      {GlobalEventsColumn::eventType, "eventType"},
      {GlobalEventsColumn::eventSource, "eventSource"},
      {GlobalEventsColumn::eventStartTime, "eventStartTime"},
      {GlobalEventsColumn::eventDesc, "eventDesc"},
      {GlobalEventsColumn::eventResult, "eventResult"},
      {GlobalEventsColumn::eventProgress, "eventProgress"}}},
    {TableName::KanjiVG, {{KanjiVGColumn::ID, "ID"}, {KanjiVGColumn::KVG, "KVG"}, {KanjiVGColumn::SVG, "SVG"}}},
    {TableName::KanjiVG_group,
     {{KanjiVGGroupColumn::ID, "ID"},
      {KanjiVGGroupColumn::groupID, "groupID"},
      {KanjiVGGroupColumn::groupNUM, "groupNUM"},
      {KanjiVGGroupColumn::bottom, "bottom"},
      {KanjiVGGroupColumn::element, "element"},
      {KanjiVGGroupColumn::jis, "jis"},
      {KanjiVGGroupColumn::kamae, "kamae"},
      {KanjiVGGroupColumn::left, "left"},
      {KanjiVGGroupColumn::nelson, "nelson"},
      {KanjiVGGroupColumn::number, "number"},
      {KanjiVGGroupColumn::nyo, "nyo"},
      {KanjiVGGroupColumn::nyoc, "nyoc"},
      {KanjiVGGroupColumn::original, "original"},
      {KanjiVGGroupColumn::part, "part"},
      {KanjiVGGroupColumn::partial, "partial"},
      {KanjiVGGroupColumn::phon, "phon"},
      {KanjiVGGroupColumn::position, "position"},
      {KanjiVGGroupColumn::radical, "radical"},
      {KanjiVGGroupColumn::radicalForm, "radicalForm"},
      {KanjiVGGroupColumn::right, "right"},
      {KanjiVGGroupColumn::tare, "tare"},
      {KanjiVGGroupColumn::tarec, "tarec"},
      {KanjiVGGroupColumn::top, "top"},
      {KanjiVGGroupColumn::tradForm, "tradForm"},
      {KanjiVGGroupColumn::tradit, "tradit"},
      {KanjiVGGroupColumn::variant, "variant"}}},
    {TableName::KanjiVG_stroke,
     {{KanjiVGStrokeColumn::ID, "ID"},
      {KanjiVGStrokeColumn::strokeID, "strokeID"},
      {KanjiVGStrokeColumn::type, "type"},
      {KanjiVGStrokeColumn::d, "d"}}},
    {TableName::TatoebaJPNExamples,
     {{TatoebaJPNExamplesColumn::ID, "ID"}, {TatoebaJPNExamplesColumn::example, "example"}}},
    {TableName::TatoebaRUSExamples,
     {{TatoebaRUSExamplesColumn::ID, "ID"}, {TatoebaRUSExamplesColumn::example, "example"}}},
    {TableName::TatoebaENGExamples,
     {{TatoebaENGExamplesColumn::ID, "ID"}, {TatoebaENGExamplesColumn::example, "example"}}},
    {TableName::TatoebaJPNRUSLinks,
     {{TatoebaJPNRUSLinksColumn::ID, "ID"},
      {TatoebaJPNRUSLinksColumn::JPNID, "JPNID"},
      {TatoebaJPNRUSLinksColumn::RUSID, "RUSID"}}},
    {TableName::TatoebaJPNENGLinks,
     {{TatoebaJPNENGLinksColumn::ID, "ID"},
      {TatoebaJPNENGLinksColumn::JPNID, "JPNID"},
      {TatoebaJPNENGLinksColumn::ENGID, "ENGID"}}},
    {TableName::TatoebaTranscriptions,
     {{TatoebaTranscriptionsColumn::ID, "ID"},
      {TatoebaTranscriptionsColumn::TatoebaID, "TatoebaID"},
      {TatoebaTranscriptionsColumn::transcription, "transcription"}}},
    {TableName::TatoebaAudio,
     {{TatoebaAudioColumn::ID, "ID"},
      {TatoebaAudioColumn::AudioID, "AudioID"},
      {TatoebaAudioColumn::Author, "Author"},
      {TatoebaAudioColumn::License, "License"},
      {TatoebaAudioColumn::AuthorLink, "AuthorLink"}}},
    {TableName::TatoebaIndices,
     {{TatoebaIndicesColumn::ID, "ID"},
      {TatoebaIndicesColumn::plain_form, "plain_form"},
      {TatoebaIndicesColumn::reading, "reading"},
      {TatoebaIndicesColumn::sense, "sense"},
      {TatoebaIndicesColumn::as_written, "as_written"},
      {TatoebaIndicesColumn::good_example, "good_example"},
      {TatoebaIndicesColumn::TatoebaID, "TatoebaID"}}},
    {TableName::JLPT, {{JLPTColumn::ID, "ID"}, {JLPTColumn::level, "level"}, {JLPTColumn::word, "word"}}},
    {TableName::WordNetSynonyms,
     {{WordNetSynonymsColumn::ID, "ID"},
      {WordNetSynonymsColumn::wordID, "wordID"},
      {WordNetSynonymsColumn::wordLemma, "wordLemma"},
      {WordNetSynonymsColumn::synonymID, "synonymID"},
      {WordNetSynonymsColumn::synonymLemma, "synonymLemma"}}},
    {TableName::UniDic,
     {{UniDicColumn::ID, "ID"},
      {UniDicColumn::surface, "surface"},
      {UniDicColumn::left_id, "left_id"},
      {UniDicColumn::right_id, "right_id"},
      {UniDicColumn::cost, "cost"},
      {UniDicColumn::POS1, "POS1"},
      {UniDicColumn::POS2, "POS2"},
      {UniDicColumn::POS3, "POS3"},
      {UniDicColumn::POS4, "POS4"},
      {UniDicColumn::conjugation_type, "conjugation_type"},
      {UniDicColumn::conjugation_form, "conjugation_form"},
      {UniDicColumn::lemma_reading, "lemma_reading"},
      {UniDicColumn::lemma, "lemma"},
      {UniDicColumn::surface_form, "surface_form"},
      {UniDicColumn::pronunciation_form, "pronunciation_form"},
      {UniDicColumn::surface_base, "surface_base"},
      {UniDicColumn::pronunciation_base, "pronunciation_base"},
      {UniDicColumn::language_type, "language_type"},
      {UniDicColumn::accent_type, "accent_type"},
      {UniDicColumn::accent_con_type, "accent_con_type"},
      {UniDicColumn::accent_mod_type, "accent_mod_type"}}},
};