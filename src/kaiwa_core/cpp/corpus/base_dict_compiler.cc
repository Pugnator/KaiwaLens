#include "base_dict_compiler.hh"
#include "dicts/transfer_timeouts.hh"
#include "dict_mgmt.hh"
#include <cstdint>
#include <curl/curl.h>
#include "logger/log.hpp"
#include "dicts/curl_tls.hh"
#include "settings/manager.hh"
#include <chrono>
#include <thread>
#include "metrics/profiler.hh"
#include <filesystem>
#include <map>
#include <sstream>
#include <cstdlib>
#include <ctime>

namespace
{
/// Certificate trust now lives in one place, because it was wrong here in
/// a way no development machine could reveal (#374).
void applyCaBundle(CURL *handle)
{
    DictManagement::applyTlsTrust(handle, Settings::getResourcesDir());
}
} // namespace

void sleepMs(int32_t milliseconds)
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
extern "C" int32_t abortOnCancel(void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    return DictManagement::isUpdateCancelled() ? 1 : 0;
}

/// Back-off sleep that wakes up to notice a cancel. The retry ladder waits
/// 5s, 10s, 15s, 20s between attempts; sleeping through that flag is the
/// other half of an unresponsive Cancel.
void cancellableSleepMs(int32_t totalMs)
{
    constexpr int32_t kSliceMs = 100;
    for (int32_t elapsed = 0; elapsed < totalMs; elapsed += kSliceMs)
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
    if (curl_handle == nullptr)
    {
        // Rare - it means libcurl could not allocate - but every
        // curl_easy_setopt below would then be a null dereference, turning
        // resource exhaustion into a crash (#F13).
        LOG_DEBUG("curl_easy_init failed; cannot check the timestamp of {}\n", url);
        curl_global_cleanup();
        return 0;
    }
    curl_easy_setopt(curl_handle, CURLOPT_URL, url.c_str());
    // Cancellable and bounded, like the download below. A host that accepts
    // the connection and then says nothing would otherwise hang the whole
    // update with no way out and no time limit.
    curl_easy_setopt(curl_handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl_handle, CURLOPT_XFERINFOFUNCTION, &abortOnCancel);
    Transfer::applyTimeouts(curl_handle, Transfer::Kind::Request);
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
        LOG_DEBUG("CURL error: {} ({})\n", static_cast<uint32_t>(retcode),
                  errbuf[0] ? errbuf : curl_easy_strerror(retcode));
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

std::string BaseDictCompiler::dateText(time_t t)
{
    char text[32] = {}; // ctime's 26 bytes, with room to spare
#ifdef _WIN32
    const bool ok = ctime_s(text, sizeof text, &t) == 0;
#else
    const bool ok = ctime_r(&t, text) != nullptr;
#endif
    return ok ? std::string(text) : std::string();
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
    if (curl_handle == nullptr)
    {
        LOG_DEBUG("curl_easy_init failed; cannot download {}\n", url);
        return std::string();
    }
    curl_easy_setopt(curl_handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl_handle, CURLOPT_VERBOSE, 0L);
    // Progress reporting stays off; the callback exists purely so a cancel
    // can interrupt a transfer in flight (#360 review).
    curl_easy_setopt(curl_handle, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl_handle, CURLOPT_XFERINFOFUNCTION, &abortOnCancel);
    curl_easy_setopt(curl_handle, CURLOPT_FOLLOWLOCATION, 1L);
    DictManagement::keepRedirectsOnHttps(curl_handle, url);
    curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, &downloadCallback);
    curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl_handle, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
    applyCaBundle(curl_handle);

    curl_easy_setopt(curl_handle, CURLOPT_FAILONERROR, true);
    // No overall limit: ten minutes used to cut a 291 MB corpus off at
    // about 75 MB on a 1 Mbit/s line (dicts/transfer_timeouts.hh).
    Transfer::applyTimeouts(curl_handle, Transfer::Kind::Download);

    char errbuf[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl_handle, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl_handle, CURLOPT_USERAGENT, "Mozilla/5.0...");

    LOG_DEBUG("Downloading {} to {}\n", url, targetFilename);
    errno = 0;
    FILE *targetFile;

#ifdef _WIN32
    if (int32_t fileErr = fopen_s(&targetFile, targetFilename.c_str(), "wb"); fileErr != 0)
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
    const int32_t max_attempts = 5;
    CURLcode retcode = CURLE_FAILED_INIT;

    for (int32_t i = 1; i <= max_attempts; i++)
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
        LOG_DEBUG("CURL error: {} ({})\n", static_cast<uint32_t>(retcode),
                  errbuf[0] ? errbuf : curl_easy_strerror(retcode));
        cancellableSleepMs(5000 * i);
        LOG_DEBUG("Retrying download... Attempt {}/{}\n", i, max_attempts);
    }

    if (CURLE_OK != retcode)
    {
        LOG_DEBUG("CURL error: {0}\n", errbuf);
    }
    // The last buffered bytes reach the disk only here: a failed close is a
    // truncated download, which the parser would take for the whole file.
    const bool closed = fclose(targetFile) == 0;
    if (CURLE_OK == retcode && !closed)
    {
        LOG_DEBUG("Cannot finish writing {}\n", targetFilename);
        retcode = CURLE_WRITE_ERROR;
    }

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

// tableNames and SQLBuilder::tableColumnNames now live in
// sql_names.cc — they are schema data, and readers need them without
// the download machinery in this file (#370).