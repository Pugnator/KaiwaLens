/**
 * @file asr_model.cc
 * @brief The speech model Hear listens with (spec 066): pins, check, fetch.
 */

#include "update/asr_model.hh"

#include "dicts/curl_tls.hh"
#include "dicts/transfer_timeouts.hh"
#include "logger/log.hpp"
#include "nihongo/anki/ac_json.hh"
#include "settings/manager.hh"
#include "update/model_updater.hh"

#include <curl/curl.h>

#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

namespace fs = std::filesystem;

namespace Update::AsrModel
{
namespace
{
std::string readText(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool isFileUrl(const std::string &url)
{
    return url.rfind("file://", 0) == 0;
}

fs::path fileUrlToPath(const std::string &url)
{
    std::string path = url.substr(7);
    if (path.size() >= 3 && path[0] == '/' && std::isalpha(static_cast<uint8_t>(path[1])) && path[2] == ':')
    {
        path.erase(0, 1);
    }
    return fs::path(path);
}

struct Fetch
{
    std::ofstream *out = nullptr;
    const std::atomic<bool> *cancel = nullptr;
    int64_t before = 0; ///< bytes of the files already fetched
    int64_t total = 0;
    const Progress *progress = nullptr;
};

size_t writeToStream(const char *data, size_t size, size_t count, void *user)
{
    auto *fetch = static_cast<Fetch *>(user);
    fetch->out->write(data, static_cast<std::streamsize>(size * count));
    return fetch->out->good() ? size * count : 0;
}

int onProgress(void *user, curl_off_t /*downTotal*/, curl_off_t downNow, curl_off_t /*upTotal*/, curl_off_t /*upNow*/)
{
    auto *fetch = static_cast<Fetch *>(user);
    if (fetch->cancel->load(std::memory_order_relaxed))
    {
        return 1; // curl ends the transfer
    }
    if (*fetch->progress)
    {
        (*fetch->progress)(fetch->before + static_cast<int64_t>(downNow), fetch->total);
    }
    return 0;
}

/// One file to @p target. Done, Cancelled or Failed; the checksum is the caller's.
Result fetchFile(const File &file, const fs::path &target, Fetch &fetch)
{
    if (isFileUrl(file.url))
    {
        std::error_code ec;
        fs::copy_file(fileUrlToPath(file.url), target, fs::copy_options::overwrite_existing, ec);
        if (ec)
        {
            return Result::Failed;
        }
        if (*fetch.progress)
        {
            (*fetch.progress)(fetch.before + file.size, fetch.total);
        }
        return Result::Done;
    }
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out.good())
    {
        return Result::Failed;
    }
    CURL *curl = curl_easy_init();
    if (curl == nullptr)
    {
        return Result::Failed;
    }
    fetch.out = &out;
    DictManagement::applyTlsTrust(curl, Settings::getResourcesDir());
    curl_easy_setopt(curl, CURLOPT_URL, file.url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    DictManagement::keepRedirectsOnHttps(curl, file.url);
    Transfer::applyTimeouts(curl, Transfer::Kind::Download);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToStream);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &fetch);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, onProgress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &fetch);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    out.close();
    if (rc == CURLE_ABORTED_BY_CALLBACK)
    {
        return Result::Cancelled;
    }
    return rc == CURLE_OK ? Result::Done : Result::Failed;
}
} // namespace

std::optional<Pins> readPins(const std::string &modelJson)
{
    std::string_view text(modelJson);
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF")
    {
        text.remove_prefix(3);
    }
    const auto parsed = Anki::parseJson(std::string(text));
    if (!parsed || !parsed->isObject() || !parsed->has("name") || !(*parsed)["name"].isString() ||
        !parsed->has("download") || !(*parsed)["download"].isArray() || !parsed->has("sha256"))
    {
        return std::nullopt;
    }
    Pins pins;
    pins.name = (*parsed)["name"].asString();
    if (pins.name.empty())
    {
        return std::nullopt;
    }
    const auto &sums = (*parsed)["sha256"];
    for (const auto &entry : (*parsed)["download"].arrayItems())
    {
        if (!entry.isObject() || !entry.has("name") || !entry["name"].isString() || !entry.has("url") ||
            !entry["url"].isString())
        {
            return std::nullopt;
        }
        File file;
        file.name = entry["name"].asString();
        file.url = entry["url"].asString();
        file.size = entry.has("size") ? entry["size"].asInt(0) : 0;
        if (file.name.empty() || file.url.empty() || !sums.isObject() || !sums.has(file.name) ||
            !sums[file.name].isString())
        {
            return std::nullopt;
        }
        file.sha256 = sums[file.name].asString();
        // A pin that could write outside the model's folder is invalid.
        if (file.name.find('/') != std::string::npos || file.name.find('\\') != std::string::npos ||
            file.name.find("..") != std::string::npos)
        {
            return std::nullopt;
        }
        pins.files.push_back(std::move(file));
    }
    if (pins.files.empty())
    {
        return std::nullopt;
    }
    return pins;
}

std::optional<Pins> readPinsFile(const std::string &path)
{
    std::error_code ec;
    if (!fs::exists(fs::path(path), ec))
    {
        return std::nullopt;
    }
    return readPins(readText(fs::path(path)));
}

bool installed(const std::string &modelDir)
{
    const fs::path dir(modelDir);
    const auto pins = readPinsFile((dir / "model.json").string());
    if (!pins)
    {
        return false;
    }
    std::error_code ec;
    for (const File &file : pins->files)
    {
        const auto size = fs::file_size(dir / file.name, ec);
        if (ec || (file.size > 0 && static_cast<int64_t>(size) != file.size))
        {
            return false;
        }
    }
    return true;
}

Result download(const std::string &pinsFile, const std::string &modelsRoot, const Progress &progress,
                const std::atomic<bool> &cancel, std::string &detail)
{
    const auto pins = readPinsFile(pinsFile);
    if (!pins)
    {
        detail = "the model's pins are unreadable: " + pinsFile;
        return Result::Failed;
    }
    const fs::path root(modelsRoot);
    const fs::path staging = root / (".staging-" + pins->name);
    const fs::path live = root / pins->name;
    std::error_code ec;
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    if (ec)
    {
        detail = "cannot make " + staging.string();
        return Result::Failed;
    }
    const auto leave = [&](Result result)
    {
        std::error_code ignored;
        fs::remove_all(staging, ignored);
        return result;
    };

    Fetch fetch;
    fetch.cancel = &cancel;
    fetch.total = pins->totalBytes();
    fetch.progress = &progress;
    for (const File &file : pins->files)
    {
        if (cancel.load(std::memory_order_relaxed))
        {
            return leave(Result::Cancelled);
        }
        LOG_INFO("Speech model: fetching {}\n", file.name);
        const fs::path target = staging / file.name;
        const Result got = fetchFile(file, target, fetch);
        if (got != Result::Done)
        {
            detail = "could not fetch " + file.name;
            return leave(got);
        }
        if (!Update::verifyFileSha256(target.string(), file.sha256))
        {
            detail = "checksum mismatch: " + file.name;
            return leave(Result::Corrupt);
        }
        fetch.before += file.size;
    }
    fs::copy_file(fs::path(pinsFile), staging / "model.json", fs::copy_options::overwrite_existing, ec);
    if (ec)
    {
        detail = "cannot write model.json";
        return leave(Result::Failed);
    }
    fs::remove_all(live, ec);
    fs::rename(staging, live, ec);
    if (ec)
    {
        detail = "cannot move the model into place: " + ec.message();
        return leave(Result::Failed);
    }
    if (progress)
    {
        progress(fetch.total, fetch.total);
    }
    return Result::Done;
}
} // namespace Update::AsrModel
