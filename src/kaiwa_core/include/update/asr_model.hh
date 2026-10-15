/**
 * @file asr_model.hh
 * @brief The speech model Hear listens with: what it is made of, whether it
 * is installed, and fetching it (spec 066).
 *
 * The files are pinned in the model's model.json, which the installer ships
 * beside the speech helper: each file's name, source, size and SHA-256. The
 * model itself is never bundled (spec 065 FR-018): it is fetched, on the
 * learner's yes, into the models folder. Nothing goes live until every file
 * is whole and has passed its check.
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "kaiwa_api.hh"

namespace Update::AsrModel
{
/// One file of the model: where it comes from and what it must be.
struct File
{
    std::string name;
    std::string url; ///< https, or file:// (tests, a local mirror)
    std::string sha256;
    int64_t size = 0;
};

/// What a model.json pins.
struct Pins
{
    std::string name;
    std::vector<File> files;

    [[nodiscard]] int64_t totalBytes() const
    {
        int64_t total = 0;
        for (const File &file : files)
        {
            total += file.size;
        }
        return total;
    }
};

/// Parse a model.json. Nullopt when it names no model, has no "download" list,
/// a file lacks a name, source or checksum, or a name could leave the folder.
KAIWA_API std::optional<Pins> readPins(const std::string &modelJson);

/// The pins of the model.json at @p path, nullopt when unreadable or invalid.
KAIWA_API std::optional<Pins> readPinsFile(const std::string &path);

/// True when @p modelDir holds a model.json and every file it pins, each of
/// its pinned size. Sizes, not checksums: this is asked at each Hear start,
/// and the speech helper checks the contents itself before it says ready.
KAIWA_API bool installed(const std::string &modelDir);

enum class Result
{
    Done,
    Failed,    ///< a file could not be fetched, or the disk refused it
    Cancelled, ///< the caller asked to stop
    Corrupt,   ///< a file arrived and did not match its checksum
    NoSpace    ///< the disk has not room for the model; nothing was fetched
};

/// Bytes received of the bytes expected, over all the files.
using Progress = std::function<void(int64_t done, int64_t total)>;

/// Fetch the model pinned by @p pinsFile into @p modelsRoot/<name>/, through a
/// staging folder beside it. Blocking: call it from a worker thread. @p cancel
/// is read between and during transfers. @p detail says what went wrong, for
/// the log.
KAIWA_API Result download(const std::string &pinsFile, const std::string &modelsRoot, const Progress &progress,
                          const std::atomic<bool> &cancel, std::string &detail);
} // namespace Update::AsrModel
