/**
 * @file model_updater.cc
 * @brief Runtime OCR model bundle updates (issue #281).
 */

#include "update/model_updater.hh"
#include "dicts/transfer_timeouts.hh"

#include "logger/log.hpp"
#include "nihongo/anki/ac_json.hh"

#include <cstdint>
#include <picosha2.h>

#include <curl/curl.h>
#include "dicts/curl_tls.hh"
#include "settings/manager.hh"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace Update
{
namespace
{
size_t writeToString(const char *data, size_t size, size_t nmemb, void *userp)
{
    auto *buf = static_cast<std::string *>(userp);
    buf->append(data, size * nmemb);
    return size * nmemb;
}

size_t writeToStream(const char *data, size_t size, size_t nmemb, void *userp)
{
    auto *out = static_cast<std::ofstream *>(userp);
    out->write(data, static_cast<std::streamsize>(size * nmemb));
    return out->good() ? size * nmemb : 0;
}

bool isFileUrl(const std::string &url)
{
    return url.rfind("file://", 0) == 0;
}

/// file:// URL → filesystem path (handles file:///C:/... and file:///home/...).
fs::path fileUrlToPath(const std::string &url)
{
    std::string path = url.substr(7); // strip "file://"
    // file:///C:/x — drop the leading slash before a drive letter.
    if (path.size() >= 3 && path[0] == '/' && std::isalpha(static_cast<uint8_t>(path[1])) && path[2] == ':')
    {
        path.erase(0, 1);
    }
    return fs::path(path);
}

bool fetchToString(const std::string &url, std::string &out)
{
    if (isFileUrl(url))
    {
        std::ifstream in(fileUrlToPath(url), std::ios::binary);
        if (!in.good())
        {
            return false;
        }
        out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return true;
    }

    CURL *curl = curl_easy_init();
    if (curl == nullptr)
    {
        return false;
    }

    // Certificate trust: without this every https request fails on a
    // machine that never installed the toolchain (#374).
    //
    // After the null check, not before it: this used to hand a possibly
    // null handle to applyTlsTrust and only then test it (#F13).
    DictManagement::applyTlsTrust(curl, Settings::getResourcesDir());
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    DictManagement::keepRedirectsOnHttps(curl, url);
    Transfer::applyTimeouts(curl, Transfer::Kind::Request);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToString);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    return rc == CURLE_OK;
}

bool downloadToFile(const std::string &url, const fs::path &target)
{
    if (isFileUrl(url))
    {
        std::error_code ec;
        fs::copy_file(fileUrlToPath(url), target, fs::copy_options::overwrite_existing, ec);
        return !ec;
    }

    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out.good())
    {
        return false;
    }

    CURL *curl = curl_easy_init();
    if (curl == nullptr)
    {
        return false;
    }

    // Certificate trust: without this every https request fails on a
    // machine that never installed the toolchain (#374).
    //
    // After the null check, not before it: this used to hand a possibly
    // null handle to applyTlsTrust and only then test it (#F13).
    DictManagement::applyTlsTrust(curl, Settings::getResourcesDir());
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    DictManagement::keepRedirectsOnHttps(curl, url);
    Transfer::applyTimeouts(curl, Transfer::Kind::Download);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToStream);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    out.close();

    if (rc != CURLE_OK)
    {
        std::error_code ec;
        fs::remove(target, ec);
        return false;
    }
    return true;
}

std::string toLowerHex(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](uint8_t c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
} // namespace

std::optional<ModelManifest> parseModelManifest(const std::string &json)
{
    // Tolerate a UTF-8 BOM — manifests edited on Windows commonly carry one.
    std::string_view text(json);
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF")
    {
        text.remove_prefix(3);
    }
    const auto parsed = Anki::parseJson(std::string(text));
    if (!parsed || !parsed->isObject())
    {
        return std::nullopt;
    }

    ModelManifest manifest;
    if (!parsed->has("version") || !(*parsed)["version"].isString())
    {
        return std::nullopt;
    }
    manifest.version = (*parsed)["version"].asString();
    if (manifest.version.empty())
    {
        return std::nullopt;
    }

    if (!parsed->has("files") || !(*parsed)["files"].isArray())
    {
        return std::nullopt;
    }

    for (const auto &entry : (*parsed)["files"].arrayItems())
    {
        if (!entry.isObject())
        {
            return std::nullopt;
        }
        ModelFileSpec spec;
        if (entry.has("name") && entry["name"].isString())
        {
            spec.name = entry["name"].asString();
        }
        if (entry.has("url") && entry["url"].isString())
        {
            spec.url = entry["url"].asString();
        }
        if (entry.has("sha256") && entry["sha256"].isString())
        {
            spec.sha256 = toLowerHex(entry["sha256"].asString());
        }
        if (spec.name.empty() || spec.url.empty() || spec.sha256.empty())
        {
            return std::nullopt;
        }
        // A manifest that could write outside the models directory is invalid.
        if (spec.name.find('/') != std::string::npos || spec.name.find('\\') != std::string::npos ||
            spec.name.find("..") != std::string::npos)
        {
            return std::nullopt;
        }
        manifest.files.push_back(std::move(spec));
    }

    if (manifest.files.empty())
    {
        return std::nullopt;
    }
    return manifest;
}

std::string installedModelVersion(const std::string &modelsDir)
{
    std::ifstream in(fs::path(modelsDir) / "models_version.txt");
    if (!in.good())
    {
        return {};
    }
    std::string version;
    std::getline(in, version);
    while (!version.empty() && (version.back() == '\r' || version.back() == '\n' || version.back() == ' '))
    {
        version.pop_back();
    }
    return version;
}

bool verifyFileSha256(const std::string &path, const std::string &expectedHex)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.good())
    {
        return false;
    }
    std::vector<uint8_t> hash(picosha2::k_digest_size);
    picosha2::hash256(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(), hash.begin(), hash.end());
    return picosha2::bytes_to_hex_string(hash.begin(), hash.end()) == toLowerHex(expectedHex);
}

ModelUpdateStatus updateModels(const std::string &manifestUrl, const std::string &modelsDir, std::string &statusMessage)
{
    // No manifest configured means the models are welded to the build (#281):
    // pinned by SHA256 at configure time, verified on download, shipped by the
    // installer, and replaced only by installing a newer build. Say that,
    // rather than attempting a fetch against an empty URL and reporting the
    // resulting failure as though something were wrong.
    if (manifestUrl.empty())
    {
        statusMessage = "Models are fixed at build time; install a newer build to change them.";
        return ModelUpdateStatus::UpToDate;
    }

    // ── 1. Manifest ────────────────────────────────────────────────────────
    std::string manifestJson;
    if (!fetchToString(manifestUrl, manifestJson))
    {
        statusMessage = "Model manifest unavailable (" + manifestUrl + ")";
        return ModelUpdateStatus::ManifestUnavailable;
    }

    const auto manifest = parseModelManifest(manifestJson);
    if (!manifest)
    {
        statusMessage = "Model manifest is malformed";
        return ModelUpdateStatus::ManifestUnavailable;
    }

    const std::string installed = installedModelVersion(modelsDir);
    if (installed == manifest->version)
    {
        statusMessage = "Models are up to date (" + installed + ")";
        return ModelUpdateStatus::UpToDate;
    }

    LOG_INFO("Model update: '{}' -> '{}'\n", installed.empty() ? "<none>" : installed, manifest->version);

    // ── 2. Download + verify into staging ──────────────────────────────────
    const fs::path dir(modelsDir);
    const fs::path staging = dir / ".staging";
    std::error_code ec;
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    if (ec)
    {
        statusMessage = "Cannot create staging directory";
        return ModelUpdateStatus::DownloadFailed;
    }

    for (const auto &file : manifest->files)
    {
        const fs::path stagedFile = staging / file.name;
        LOG_INFO("Model update: downloading {}\n", file.name);
        if (!downloadToFile(file.url, stagedFile))
        {
            statusMessage = "Download failed: " + file.name;
            fs::remove_all(staging, ec);
            return ModelUpdateStatus::DownloadFailed;
        }
        if (!verifyFileSha256(stagedFile.string(), file.sha256))
        {
            statusMessage = "Checksum mismatch: " + file.name;
            fs::remove_all(staging, ec);
            return ModelUpdateStatus::VerifyFailed;
        }
    }

    // ── 3. Atomic-ish swap with rollback ───────────────────────────────────
    std::vector<fs::path> swappedLive; // live files replaced so far
    bool swapOk = true;
    for (const auto &file : manifest->files)
    {
        const fs::path live = dir / file.name;
        const fs::path backup = dir / (file.name + ".old");
        fs::remove(backup, ec);
        if (fs::exists(live, ec))
        {
            fs::rename(live, backup, ec);
            if (ec)
            {
                swapOk = false;
                break;
            }
        }
        fs::rename(staging / file.name, live, ec);
        if (ec)
        {
            // Put this file's backup back before rolling back the rest.
            fs::rename(backup, live, ec);
            swapOk = false;
            break;
        }
        swappedLive.push_back(live);
    }

    if (!swapOk)
    {
        for (const auto &live : swappedLive)
        {
            const fs::path backup = live.string() + ".old";
            fs::remove(live, ec);
            fs::rename(backup, live, ec);
        }
        fs::remove_all(staging, ec);
        statusMessage = "File swap failed — previous models restored";
        return ModelUpdateStatus::SwapFailed;
    }

    for (const auto &file : manifest->files)
    {
        fs::remove(dir / (file.name + ".old"), ec);
    }
    fs::remove_all(staging, ec);

    std::ofstream stamp(dir / "models_version.txt", std::ios::trunc);
    stamp << manifest->version << "\n";

    statusMessage = "Models updated to " + manifest->version;
    LOG_INFO("Model update: complete ({})\n", manifest->version);
    return ModelUpdateStatus::Updated;
}
} // namespace Update
