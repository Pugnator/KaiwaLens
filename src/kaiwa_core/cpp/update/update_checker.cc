/**
 * @file update_checker.cc
 * @brief Fetches latest.json via libcurl, parses with Anki::JsonValue,
 *        and compares versions to determine if an update is available.
 */

#include "update/update_checker.hpp"
#include "dicts/transfer_timeouts.hpp"
#include "update/model_updater.hpp"
#include "logger/log.hpp"
#include <curl/curl.h>
#include "dicts/curl_tls.hpp"
#include "settings/manager.hpp"
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <format>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string_view>

namespace Update
{

namespace
{

// ─── curl write callback ───────────────────────────────────────────
size_t writeCallback(const char *data, size_t size, size_t nmemb, void *userp)
{
    auto *buf = static_cast<std::string *>(userp);
    size_t totalSize = size * nmemb;
    buf->append(data, totalSize);
    return totalSize;
}

// ─── minimal JSON field extractor ──────────────────────────────────
// We only need a handful of string fields from a flat JSON object.
// Instead of pulling in a full parser, do simple key:"value" extraction.

/// Skip whitespace, return position.
size_t skipWs(const std::string &s, size_t pos)
{
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos])))
    {
        ++pos;
    }
    return pos;
}

/// Extract a JSON string literal starting at pos (which must point to '"').
/// Advances pos past the closing quote. Returns the unescaped content.
std::string extractString(const std::string &s, size_t &pos)
{
    if (pos >= s.size() || s[pos] != '"')
    {
        return {};
    }
    ++pos; // skip opening quote
    std::string result;
    while (pos < s.size() && s[pos] != '"')
    {
        if (s[pos] == '\\' && pos + 1 < s.size())
        {
            ++pos;
            switch (s[pos])
            {
            case '"':
                result += '"';
                break;
            case '\\':
                result += '\\';
                break;
            case '/':
                result += '/';
                break;
            case 'n':
                result += '\n';
                break;
            case 'r':
                result += '\r';
                break;
            case 't':
                result += '\t';
                break;
            default:
                result += s[pos];
                break;
            }
        }
        else
        {
            result += s[pos];
        }
        ++pos;
    }
    if (pos < s.size())
    {
        ++pos; // skip closing quote
    }
    return result;
}

/// Parse a flat JSON object { "key": "value", ... } into a map.
/// Only string values are extracted; numeric/bool/nested are skipped.
std::vector<std::pair<std::string, std::string>> parseFlatJson(const std::string &json)
{
    std::vector<std::pair<std::string, std::string>> fields;
    size_t pos = skipWs(json, 0);
    if (pos >= json.size() || json[pos] != '{')
    {
        return fields;
    }
    ++pos; // skip '{'

    while (pos < json.size())
    {
        pos = skipWs(json, pos);
        if (pos >= json.size() || json[pos] == '}')
        {
            return fields;
        }
        if (json[pos] == ',')
        {
            ++pos;
            continue;
        }

        // key
        std::string key = extractString(json, pos);
        if (key.empty())
        {
            return fields;
        }

        // colon
        pos = skipWs(json, pos);
        if (pos >= json.size() || json[pos] != ':')
        {
            return fields;
        }
        ++pos;
        pos = skipWs(json, pos);

        // value — we only care about strings
        if (pos < json.size() && json[pos] == '"')
        {
            std::string val = extractString(json, pos);
            fields.emplace_back(std::move(key), std::move(val));
        }
        else
        {
            // skip non-string value (number, bool, null, nested)
            while (pos < json.size() && json[pos] != ',' && json[pos] != '}')
            {
                ++pos;
            }
        }
    }
    return fields;
}

std::string getField(const std::vector<std::pair<std::string, std::string>> &fields, std::string_view key)
{
    for (const auto &[k, v] : fields)
    {
        if (k == key)
        {
            return v;
        }
    }
    return {};
}

// ─── version parsing ──────────────────────────────────────────────

std::vector<int> parseVersion(const std::string &ver)
{
    std::vector<int> parts;
    std::istringstream ss(ver);
    std::string token;
    while (std::getline(ss, token, '.'))
    {
        // from_chars, not stoi: a part that is not a number, or too large
        // for one, counts as 0. stoi threw out_of_range for "99999999999",
        // which nothing caught, on the update check's thread.
        int value = 0;
        const char *first = token.data();
        const char *last = token.data() + token.size();
        const auto [end, error] = std::from_chars(first, last, value);
        parts.push_back(error == std::errc{} && end != first ? value : 0);
    }
    return parts;
}

} // anonymous namespace

// ═══════════════════════════════════════════════════════════════════════

std::uint64_t pruneInstallerStaging(const std::string &stagingDir, const std::string &installerPrefix,
                                    const std::string &runningVersion)
{
    namespace fs = std::filesystem;
    std::uint64_t freed = 0;
    std::error_code ec;
    if (stagingDir.empty() || !fs::is_directory(stagingDir, ec))
    {
        return freed;
    }

    for (fs::directory_iterator it(stagingDir, ec), end; !ec && it != end; it.increment(ec))
    {
        std::error_code entryEc;
        if (!it->is_regular_file(entryEc))
        {
            continue;
        }
        const std::string name = it->path().filename().string();

        bool debris = false;
        if (name.ends_with(".part"))
        {
            // A download that never finished. downloadFile renames only a
            // verified file, so a .part is never something to resume.
            debris = true;
        }
        else if (name.starts_with(installerPrefix) && name.ends_with(".exe"))
        {
            const std::string version = name.substr(installerPrefix.size(), name.size() - installerPrefix.size() - 4);
            // Kept only while it is still an update to THIS installation.
            debris = !version.empty() && !isNewerVersion(runningVersion, version);
        }
        if (!debris)
        {
            continue;
        }

        const auto bytes = it->file_size(entryEc);
        if (fs::remove(it->path(), entryEc))
        {
            freed += entryEc ? 0 : static_cast<std::uint64_t>(bytes);
            LOG_INFO("Update staging: removed {}\n", name);
        }
    }
    return freed;
}

bool isNewerVersion(const std::string &localVersion, const std::string &remoteVersion)
{
    auto local = parseVersion(localVersion);
    auto remote = parseVersion(remoteVersion);

    // Pad to same length
    while (local.size() < remote.size())
    {
        local.push_back(0);
    }
    while (remote.size() < local.size())
    {
        remote.push_back(0);
    }

    for (size_t i = 0; i < local.size(); ++i)
    {
        if (remote[i] > local[i])
        {
            return true;
        }
        if (remote[i] < local[i])
        {
            return false;
        }
    }
    return false;
}

namespace
{
/// The check's progress callback: nothing to report, only a way out.
int abortWhenCancelled(void *clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    const auto *cancel = static_cast<const std::atomic<bool> *>(clientp);
    return cancel != nullptr && cancel->load() ? 1 : 0;
}
} // namespace

UpdateInfo checkForUpdate(const std::string &currentVersion, const std::string &updateUrl,
                          const std::atomic<bool> *cancel)
{
    UpdateInfo info;

    CURL *curl = curl_easy_init();
    if (!curl)
    {
        info.error = "Failed to initialize libcurl";
        return info;
    }

    // Certificate trust: without this every https request fails on a
    // machine that never installed the toolchain (#374).
    //
    // After the null check, not before it: this used to call applyTlsTrust
    // and curl_easy_setopt on a possibly null handle and test it only
    // afterwards (#F13).
    const std::string trust = DictManagement::applyTlsTrust(curl, Settings::getResourcesDir());
    LOG_DEBUG("Update check TLS trust: {}\n", trust);
    char errbuf[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);

    std::string responseBody;

    curl_easy_setopt(curl, CURLOPT_URL, updateUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBody);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    // Patient for slow lines (it used to allow 8 s in all), and cancellable,
    // so a patient check never holds up an application that is quitting.
    Transfer::applyTimeouts(curl, Transfer::Kind::Request);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, abortWhenCancelled);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool> *>(cancel));
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "KaiwaLens-Updater/1.0");

    if (CURLcode res = curl_easy_perform(curl); res != CURLE_OK)
    {
        if (res == CURLE_OPERATION_TIMEDOUT)
        {
            info.error = "Update check timed out";
        }
        else if (res == CURLE_COULDNT_RESOLVE_HOST || res == CURLE_COULDNT_CONNECT)
        {
            info.error = "Could not reach update server";
        }
        else
        {
            info.error = std::string("HTTP error: ") +
                         (errbuf[0] != 0 ? std::string(errbuf) : std::string(curl_easy_strerror(res)));
        }

        curl_easy_cleanup(curl);
        LOG_DEBUG("Update check failed: {}\n", info.error);
        return info;
    }

    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_easy_cleanup(curl);

    if (httpCode != 200)
    {
        info.error = std::format("Update server returned HTTP {}", httpCode);
        LOG_DEBUG("Update check failed: {}\n", info.error);
        return info;
    }

    // Parse the JSON response
    auto fields = parseFlatJson(responseBody);
    if (fields.empty())
    {
        info.error = "Failed to parse update response";
        LOG_DEBUG("Update check: {}\n", info.error);
        return info;
    }

    info.version = getField(fields, "version");
    info.url = getField(fields, "url");
    info.sha256 = getField(fields, "sha256");
    info.releaseNotes = getField(fields, "release_notes");
    info.minVersion = getField(fields, "min_version");

    if (info.version.empty())
    {
        info.error = "No version field in update response";
        return info;
    }

    info.updateAvailable = isNewerVersion(currentVersion, info.version);

    LOG_INFO("Update check: current={} latest={} available={}\n", currentVersion, info.version,
             info.updateAvailable ? "yes" : "no");

    return info;
}

namespace
{
size_t writeToFile(void *data, size_t size, size_t count, void *sink)
{
    return std::fwrite(data, size, count, static_cast<std::FILE *>(sink));
}

/// What curl hands back to the progress callback: where to report, and the
/// flag that ends the transfer.
struct TransferSink
{
    const std::function<void(int)> *progress;
    const std::atomic<bool> *cancel;
};

int reportPercent(void *cb, curl_off_t total, curl_off_t got, curl_off_t, curl_off_t)
{
    const auto *sink = static_cast<const TransferSink *>(cb);
    if (sink == nullptr)
    {
        return 0;
    }
    if (sink->cancel != nullptr && sink->cancel->load())
    {
        return 1; // any non-zero: curl aborts with CURLE_ABORTED_BY_CALLBACK
    }
    if (sink->progress != nullptr && *sink->progress)
    {
        (*sink->progress)(total > 0 ? static_cast<int>((got * 100) / total) : -1);
    }
    return 0;
}
} // namespace

std::string downloadFile(const std::string &url, const std::string &destPath, const std::string &sha256,
                         const std::function<void(int)> &progress)
{
    return downloadFile(url, destPath, sha256, progress, nullptr);
}

std::string downloadFile(const std::string &url, const std::string &destPath, const std::string &sha256,
                         const std::function<void(int)> &progress, const std::atomic<bool> *cancel)
{
    std::error_code ec;
    const std::filesystem::path dest(destPath);
    std::filesystem::create_directories(dest.parent_path(), ec);
    const std::string part = destPath + ".part";

    std::FILE *out = nullptr;
#ifdef _WIN32
    fopen_s(&out, part.c_str(), "wb");
#else
    out = std::fopen(part.c_str(), "wb");
#endif
    if (out == nullptr)
    {
        return "Cannot write to " + part;
    }

    CURL *curl = curl_easy_init();
    if (curl == nullptr)
    {
        (void)std::fclose(out);
        return "Failed to initialize libcurl";
    }
    const std::string trust = DictManagement::applyTlsTrust(curl, Settings::getResourcesDir());
    LOG_DEBUG("Update check TLS trust: {}\n", trust);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    // No overall timeout — a big installer on a slow line is not an
    // error. A stalled one is (dicts/transfer_timeouts.hpp).
    Transfer::applyTimeouts(curl, Transfer::Kind::Download);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToFile);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, out);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, reportPercent);
    TransferSink sink{&progress, cancel};
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &sink);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "KaiwaLens-Updater/1.0");

    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    // The last buffered bytes reach the disk only here, and with no
    // published checksum nothing below would notice them missing.
    const bool closed = std::fclose(out) == 0;
    if (rc == CURLE_ABORTED_BY_CALLBACK)
    {
        std::filesystem::remove(part, ec);
        return std::string(kDownloadCancelled);
    }
    if (rc != CURLE_OK)
    {
        std::filesystem::remove(part, ec);
        return std::string("Download failed: ") + curl_easy_strerror(rc);
    }
    if (!closed)
    {
        std::filesystem::remove(part, ec);
        return "Cannot finish writing " + part;
    }

    // The rename gate: destPath only ever holds a verified file.
    if (!sha256.empty() && !verifyFileSha256(part, sha256))
    {
        std::filesystem::remove(part, ec);
        return "The download did not match the published checksum.";
    }
    std::filesystem::remove(destPath, ec);
    std::filesystem::rename(part, destPath, ec);
    if (ec)
    {
        return "Could not move the verified download into place: " + ec.message();
    }
    return {};
}

} // namespace Update
