/**
 * @file update_checker.cc
 * @brief Fetches latest.json via libcurl, parses with Anki::JsonValue,
 *        and compares versions to determine if an update is available.
 */

#include "update/update_checker.hh"
#include "dicts/transfer_timeouts.hh"
#include "update/model_updater.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <cstdint>
#include <curl/curl.h>
#include "dicts/curl_tls.hh"
#include "settings/manager.hh"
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
    while (pos < s.size() && std::isspace(static_cast<uint8_t>(s[pos])))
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
/// String values are extracted, and numbers as their text (size_bytes is
/// one); bool, null and nested values are skipped.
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
            // A number is kept as its text; bool, null and nested are skipped.
            const size_t start = pos;
            while (pos < json.size() && json[pos] != ',' && json[pos] != '}')
            {
                ++pos;
            }
            std::string val = json.substr(start, pos - start);
            while (!val.empty() && std::isspace(static_cast<uint8_t>(val.back())))
            {
                val.pop_back();
            }
            if (!val.empty() && (std::isdigit(static_cast<uint8_t>(val[0])) || val[0] == '-'))
            {
                fields.emplace_back(std::move(key), std::move(val));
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

std::vector<int32_t> parseVersion(const std::string &ver)
{
    std::vector<int32_t> parts;
    std::istringstream ss(ver);
    std::string token;
    while (std::getline(ss, token, '.'))
    {
        // from_chars, not stoi: a part that is not a number, or too large
        // for one, counts as 0. stoi threw out_of_range for "99999999999",
        // which nothing caught, on the update check's thread.
        int32_t value = 0;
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

        // An unfinished download of an installer is judged like the
        // installer: downloadFile resumes it (spec 017 T014), so it is worth
        // keeping for exactly as long as its version is still an update.
        const bool partial = name.ends_with(".part");
        const std::string whole = partial ? name.substr(0, name.size() - 5) : name;

        bool debris = false;
        if (whole.starts_with(installerPrefix) && whole.ends_with(".exe"))
        {
            const std::string version = whole.substr(installerPrefix.size(), whole.size() - installerPrefix.size() - 4);
            // Kept only while it is still an update to THIS installation.
            debris = !version.empty() && !isNewerVersion(runningVersion, version);
        }
        else if (partial)
        {
            // Not an installer of ours; nothing will resume it.
            debris = true;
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
int32_t abortWhenCancelled(void *clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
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
    DictManagement::keepRedirectsOnHttps(curl, updateUrl);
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
    const std::string size = getField(fields, "size_bytes");
    std::uint64_t bytes = 0;
    if (std::from_chars(size.data(), size.data() + size.size(), bytes).ec == std::errc{})
    {
        info.sizeBytes = bytes;
    }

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

/// What curl hands back to the progress callback: where to report, the
/// flag that ends the transfer, and how much was already on disk when a
/// resumed transfer began - curl counts only what this request moves.
struct TransferSink
{
    const std::function<void(int32_t)> *progress;
    const std::atomic<bool> *cancel;
    curl_off_t offset;
};

int32_t reportPercent(void *cb, curl_off_t total, curl_off_t got, curl_off_t, curl_off_t)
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
        const curl_off_t whole = total > 0 ? sink->offset + total : 0;
        (*sink->progress)(whole > 0 ? static_cast<int32_t>(((sink->offset + got) * 100) / whole) : -1);
    }
    return 0;
}

/// How one request went.
struct Attempt
{
    bool opened = false; ///< the .part could be opened for writing
    CURLcode rc = CURLE_OK;
    long http = 0;
    bool closed = false; ///< every byte reached the disk
};

/// One request into @p part: a fresh file when @p offset is 0, otherwise
/// appended to from @p offset with a Range request.
Attempt transfer(const std::string &url, const std::string &part, curl_off_t offset,
                 const std::function<void(int32_t)> &progress, const std::atomic<bool> *cancel)
{
    Attempt a;
    std::FILE *out = nullptr;
    const char *mode = offset > 0 ? "ab" : "wb";
#ifdef _WIN32
    fopen_s(&out, part.c_str(), mode);
#else
    out = std::fopen(part.c_str(), mode);
#endif
    if (out == nullptr)
    {
        return a;
    }
    a.opened = true;

    CURL *curl = curl_easy_init();
    if (curl == nullptr)
    {
        (void)std::fclose(out);
        a.rc = CURLE_FAILED_INIT;
        return a;
    }
    const std::string trust = DictManagement::applyTlsTrust(curl, Settings::getResourcesDir());
    LOG_DEBUG("Update check TLS trust: {}\n", trust);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    DictManagement::keepRedirectsOnHttps(curl, url);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    // No overall timeout — a big installer on a slow line is not an
    // error. A stalled one is (dicts/transfer_timeouts.hh).
    Transfer::applyTimeouts(curl, Transfer::Kind::Download);
    if (offset > 0)
    {
        curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE, offset);
    }
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToFile);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, out);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, reportPercent);
    TransferSink sink{&progress, cancel, offset};
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &sink);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "KaiwaLens-Updater/1.0");

    a.rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &a.http);
    curl_easy_cleanup(curl);
    // The last buffered bytes reach the disk only here, and with no
    // published checksum nothing below would notice them missing.
    a.closed = std::fclose(out) == 0;
    return a;
}

std::uintmax_t sizeOf(const std::string &path)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    return ec ? 0 : size;
}
} // namespace

std::string downloadFile(const std::string &url, const std::string &destPath, const std::string &sha256,
                         const std::function<void(int32_t)> &progress)
{
    return downloadFile(url, destPath, sha256, progress, nullptr);
}

std::string downloadFile(const std::string &url, const std::string &destPath, const std::string &sha256,
                         const std::function<void(int32_t)> &progress, const std::atomic<bool> *cancel)
{
    std::error_code ec;
    const std::filesystem::path dest(destPath);
    std::filesystem::create_directories(dest.parent_path(), ec);
    const std::string part = destPath + ".part";

    // A dropped line used to cost the whole installer again: the .part went
    // with every failure, and at the next start too (spec 017 T014). What an
    // earlier attempt left is now continued with a Range request. Twice at
    // most: the second time from zero, when the server will not continue or
    // the continued file fails the checksum - the bytes on disk were then
    // another build's (0.70.42 was published twice under one name).
    std::uintmax_t have = sizeOf(part);
    for (int32_t round = 0; round < 2; ++round)
    {
        const auto offset = static_cast<curl_off_t>(have);
        if (offset > 0)
        {
            LOG_INFO("Resuming {} from {} bytes\n", part, have);
        }
        const Attempt a = transfer(url, part, offset, progress, cancel);
        if (!a.opened)
        {
            return "Cannot write to " + part;
        }
        if (a.rc == CURLE_ABORTED_BY_CALLBACK)
        {
            // Kept: the next attempt continues from here.
            return std::string(kDownloadCancelled);
        }
        if (offset > 0 && (a.rc == CURLE_RANGE_ERROR || a.http == 416))
        {
            // The server will not continue from here. With 416 the file may
            // already be whole; the checksum says, and otherwise the next
            // round fetches it from zero.
            if (a.http == 416 && !sha256.empty() && verifyFileSha256(part, sha256))
            {
                break;
            }
            LOG_INFO("Cannot resume {} (HTTP {}); downloading it again from the start\n", part, a.http);
            std::filesystem::remove(part, ec);
            have = 0;
            continue;
        }
        if (a.rc != CURLE_OK)
        {
            // What arrived is kept for the next attempt; an empty file is
            // not worth keeping.
            if (sizeOf(part) == 0)
            {
                std::filesystem::remove(part, ec);
            }
            return std::string("Download failed: ") + curl_easy_strerror(a.rc);
        }
        if (!a.closed)
        {
            std::filesystem::remove(part, ec);
            return "Cannot finish writing " + part;
        }
        // The rename gate: destPath only ever holds a verified file.
        if (!sha256.empty() && !verifyFileSha256(part, sha256))
        {
            std::filesystem::remove(part, ec);
            if (offset > 0)
            {
                LOG_INFO("{} did not verify after resuming; downloading it again from the start\n", part);
                have = 0;
                continue;
            }
            return "The download did not match the published checksum.";
        }
        break;
    }
    if (!std::filesystem::exists(part, ec))
    {
        // Both rounds ended in a restart that never ran.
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

CheckOutcome checkOutcome(bool manual, bool failed, bool updateAvailable)
{
    RECORD_CALL();
    if (!failed && updateAvailable)
    {
        return CheckOutcome::Prompt;
    }
    if (!manual)
    {
        return CheckOutcome::Silent;
    }
    return failed ? CheckOutcome::CheckFailed : CheckOutcome::UpToDate;
}

InstallLogVerdict judgeInstallLog(std::string_view logText, bool writtenRecently)
{
    RECORD_CALL();
    if (logText.find("Installation process succeeded.") != std::string_view::npos)
    {
        return InstallLogVerdict::Succeeded;
    }
    if (logText.find("Log closed.") == std::string_view::npos && writtenRecently)
    {
        return InstallLogVerdict::StillWriting;
    }
    return InstallLogVerdict::Failed;
}

} // namespace Update
