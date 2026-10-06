/**
 * @file published_corpus.cc
 * @brief The published reader corpus: how it is built, and how one is fetched.
 *        See the header.
 */

#include "dicts/engine_tables.hh"
#include "dicts/published_corpus.hh"
#include "dicts/unidic_joins.hh"
#include "dicts/transfer_timeouts.hh"
#include "update/scratch.hh"
#include "logger/log.hpp"
#include "dicts/unpacker.hh"
#include "dicts/curl_tls.hh"
#include "settings/manager.hh"
#include "update/model_updater.hh"
#include "nihongo/anki/ac_json.hh"

#include <cstdint>
#include <fstream>
#include <curl/curl.h>
#include <cstdio>
#include <chrono>
#include <thread>
#include <cstdlib>

#include <SQLiteCpp/SQLiteCpp.h>

#include <array>
#include <filesystem>
#include <format>

namespace DictManagement
{

namespace
{

std::uint64_t fileSize(const std::string &path)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    return ec ? 0 : static_cast<std::uint64_t>(size);
}

} // namespace

/* ── The reader's corpus ─────────────────────────────────────────────── */

namespace
{
/// What KaiwaLens cannot work without, and the name to report when it is
/// absent. Each is a table that must exist AND hold at least one row: an
/// interrupted import leaves the schema behind without the data, and a
/// corpus that is empty in that particular way passes every "does the file
/// exist" check ever written.
struct ReaderContent
{
    const char *table;
    const char *displayName;
};
constexpr std::array kReaderContent = {
    ReaderContent{"KanjiElement", "JMdict (words)"},
    ReaderContent{"ReadElement", "JMdict readings"},
    ReaderContent{"GLOSS", "JMdict meanings"},
    ReaderContent{"KanjiDict", "KANJIDIC (kanji)"},
    ReaderContent{"KanjiVG", "KanjiVG (stroke order)"},
    ReaderContent{"KanjiVG_stroke", "KanjiVG strokes"},
    ReaderContent{"TatoebaJPNExamples", "Tatoeba sentences"},
    ReaderContent{"TatoebaJPNENGLinks", "Tatoeba translations"},
    ReaderContent{"TatoebaIndices", "Tatoeba word index"},
    ReaderContent{"UniDic", "UniDic (word segmentation)"},
    ReaderContent{"JLPT", "JLPT levels"},
    ReaderContent{"WordNetSynonyms", "Japanese WordNet"},
    // The card's conjugation tables (spec 032 T052): built here with
    // dict update --dict CONJUGATIONS; there is no generated fallback.
    ReaderContent{"ConjugatedForms", "conjugation tables"},
    // How words join, for the word splitting (spec 033): derived from
    // UniDic's matrix by the UniDic import, or kaiwa_cli dict derive-joins.
    ReaderContent{"UniDicContextGroup", "UniDic joining contexts"},
    ReaderContent{"UniDicGroupCost", "UniDic joining costs"},
    ReaderContent{"UniDicExactCost", "UniDic exact joining costs"},
    // What a word the dictionary lacks costs, by its characters' class
    // (spec 034): from UniDic's unk.def, by the same import.
    ReaderContent{"UniDicUnknown", "UniDic unknown words"},
    // The engine's tables (spec 038): derived from UniDic and JMdict when
    // the corpus is built, loaded at start instead of built there.
    ReaderContent{"EngineTables", "the engine tables"},
};

/// True when @p table exists in @p db and holds at least one row.
bool tableHasRows(SQLite::Database &db, const char *table)
{
    try
    {
        SQLite::Statement present(db, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name=?;");
        present.bind(1, table);
        present.executeStep();
        if (present.getColumn(0).getInt() == 0)
        {
            return false;
        }
        // EXISTS, not COUNT(*): on a table of two million rows the count
        // reads every page, and the question is only whether there is one.
        SQLite::Statement any(db, std::format("SELECT EXISTS(SELECT 1 FROM \"{}\");", table));
        any.executeStep();
        return any.getColumn(0).getInt() != 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("ReaderCorpus: {} unreadable: {}\n", table, e.what());
        return false;
    }
}

/// Pitch accent lives in UniDic columns added later (#341), so a corpus
/// built by an older version has the table and not the marks. Checked
/// separately because the fix differs: the dictionary is there, it is the
/// re-import that is owed.
bool accentMarksPresent(SQLite::Database &db)
{
    try
    {
        SQLite::Statement cols(db, "SELECT COUNT(*) FROM pragma_table_info('UniDic') WHERE name='accent_type';");
        cols.executeStep();
        if (cols.getColumn(0).getInt() == 0)
        {
            return false;
        }
        SQLite::Statement any(db, "SELECT EXISTS(SELECT 1 FROM UniDic WHERE accent_type IS NOT NULL "
                                  "AND accent_type != '');");
        any.executeStep();
        return any.getColumn(0).getInt() != 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("ReaderCorpus: accent columns unreadable: {}\n", e.what());
        return false;
    }
}
/// Why the joining tables cannot be used with this corpus's UniDic, or ""
/// when they can: read as the analyser reads them, and every context id a
/// UniDic row uses has a group.
std::string joiningTablesFault(SQLite::Database &db)
{
    WordJoins::Tables tables;
    std::string why;
    if (!WordJoins::read(db, tables, why))
    {
        return why;
    }
    try
    {
        SQLite::Statement ids(db, "SELECT MAX(CAST(left_id AS INTEGER)), MAX(CAST(right_id AS INTEGER)) FROM UniDic;");
        if (ids.executeStep())
        {
            const auto left = ids.getColumn(0).getInt64(), right = ids.getColumn(1).getInt64();
            if (left >= static_cast<std::int64_t>(tables.leftGroup.size()) ||
                right >= static_cast<std::int64_t>(tables.rightGroup.size()))
            {
                return "UniDic uses contexts the joining tables do not group";
            }
        }
        // The unknown words join through the same tables (spec 034).
        SQLite::Statement unknown(db, "SELECT MAX(left_id), MAX(right_id) FROM UniDicUnknown;");
        if (unknown.executeStep() && !unknown.getColumn(0).isNull())
        {
            if (unknown.getColumn(0).getInt64() >= static_cast<std::int64_t>(tables.leftGroup.size()) ||
                unknown.getColumn(1).getInt64() >= static_cast<std::int64_t>(tables.rightGroup.size()))
            {
                return "the unknown words use contexts the joining tables do not group";
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        return std::string("UniDic's contexts cannot be read: ") + e.what();
    }
    return {};
}
} // namespace

ReaderCorpusResult makeReaderCorpus(const std::string &sourcePath, const std::string &destPath,
                                    const std::function<void(const std::string &)> &progress)
{
    ReaderCorpusResult result;
    const auto say = [&progress](const std::string &line)
    {
        LOG_INFO("ReaderCorpus: {}\n", line);
        if (progress)
        {
            progress(line);
        }
    };

    std::error_code ec;
    if (!std::filesystem::exists(sourcePath, ec))
    {
        result.error = "Source corpus not found: " + sourcePath;
        return result;
    }
    result.sourceBytes = fileSize(sourcePath);

    try
    {
        SQLite::Database src(sourcePath, SQLite::OPEN_READONLY);

        say("checking what the corpus holds");
        for (const auto &content : kReaderContent)
        {
            if (!tableHasRows(src, content.table))
            {
                result.missing.emplace_back(content.displayName);
            }
        }
        if (!accentMarksPresent(src))
        {
            result.missing.emplace_back("UniDic pitch accent");
        }
        if (result.missing.empty())
        {
            // The joining tables must fit together and fit UniDic: a corpus
            // whose costs do not match its contexts would split text worse
            // than one with none (contracts/corpus-joins.md).
            if (const std::string fault = joiningTablesFault(src); !fault.empty())
            {
                result.error = "The UniDic joining tables are not usable: " + fault +
                               ". Rebuild them with kaiwa_cli dict derive-joins.";
                return result;
            }
            // The engine's tables must be the ones of these dictionaries
            // (spec 038): a corpus published with stale ones is refused by
            // every install that takes it.
            if (const std::string fault = EngineTables::whyUnusable(src); !fault.empty())
            {
                result.error =
                    "The engine tables are not usable: " + fault + ". Derive them with kaiwa_cli dict derive-tables.";
                return result;
            }
        }
        if (!result.missing.empty())
        {
            std::string names;
            for (const auto &name : result.missing)
            {
                names += (names.empty() ? "" : ", ") + name;
            }
            result.error = "This corpus is missing " + names +
                           " - it cannot be published. Turn those dictionaries on and rebuild first.";
            return result;
        }

        // quick_check, not integrity_check: it skips the per-index content
        // verification, which on a corpus this size is minutes rather than
        // seconds, and still catches the structural damage that would make
        // a download useless.
        say("verifying the database structure");
        {
            SQLite::Statement check(src, "PRAGMA quick_check(1);");
            check.executeStep();
            if (const std::string verdict = check.getColumn(0).getString(); verdict != "ok")
            {
                result.error = "The source corpus failed SQLite's own check: " + verdict;
                return result;
            }
        }

        say("writing the artifact");
        std::filesystem::remove(destPath, ec);
        // VACUUM INTO rather than a file copy: the source may be open in
        // another process, and this writes a consistent snapshot with no
        // WAL beside it. It reclaims free pages too, though on the corpus
        // this was measured against there were none - 871.3 MB in, 871.3
        // MB out. The consistency is the reason; the compaction is not.
        {
            SQLite::Statement vacuum(src, "VACUUM INTO ?;");
            vacuum.bind(1, destPath);
            vacuum.exec();
        }
    }
    catch (const SQLite::Exception &e)
    {
        result.error = std::string("SQLite error: ") + e.what();
        LOG_EXCEPTION("ReaderCorpus", e);
        return result;
    }

    result.outputBytes = fileSize(destPath);
    result.ok = true;
    return result;
}

/* ── Fetching the published artifact (#360/#370) ─────────────────────── */

namespace
{

std::size_t writeToStdio(void *data, std::size_t size, std::size_t count, void *sink)
{
    return std::fwrite(data, size, count, static_cast<std::FILE *>(sink));
}

std::size_t writeToString(void *data, std::size_t size, std::size_t count, void *sink)
{
    static_cast<std::string *>(sink)->append(static_cast<char *>(data), size * count);
    return size * count;
}

struct TransferState
{
    const std::function<void(const std::string &, int32_t)> *progress;
    const std::function<bool()> *cancelled;
};

int32_t reportTransfer(void *state, curl_off_t total, curl_off_t got, curl_off_t, curl_off_t)
{
    auto *s = static_cast<TransferState *>(state);
    if (s->cancelled != nullptr && *s->cancelled && (*s->cancelled)())
    {
        return 1; // aborts the transfer
    }
    if (s->progress != nullptr && *s->progress)
    {
        const int32_t percent = total > 0 ? static_cast<int32_t>((got * 100) / total) : -1;
        (*s->progress)("downloading", percent);
    }
    return 0;
}

/// GET @p url. Body goes to @p file when given, otherwise to @p body.
bool httpGet(const std::string &url, std::FILE *file, std::string *body, TransferState *state, std::string &error)
{
    CURL *curl = curl_easy_init();
    if (curl == nullptr)
    {
        error = "curl unavailable";
        return false;
    }
    const std::string trust = applyTlsTrust(curl, Settings::getResourcesDir());
    char errbuf[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    LOG_DEBUG("Corpus fetch TLS trust: {}\n", trust);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    keepRedirectsOnHttps(curl, url);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    // No overall timeout: a 62 MB body on a slow line is not an error.
    // Stalling is, so fail only when nothing moves for a while.
    Transfer::applyTimeouts(curl, Transfer::Kind::Download);
    if (file != nullptr)
    {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToStdio);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, file);
    }
    else
    {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToString);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, body);
    }
    if (state != nullptr)
    {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, reportTransfer);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, state);
    }
    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    if (rc == CURLE_ABORTED_BY_CALLBACK)
    {
        error = "cancelled";
        return false;
    }
    if (rc != CURLE_OK)
    {
        // errbuf, when curl filled it, names WHICH verification failed.
        // The generic string alone cannot distinguish an untrusted CA
        // from a certificate for the wrong hostname.
        error = errbuf[0] != 0 ? std::string(errbuf) : std::string(curl_easy_strerror(rc));
        return false;
    }
    return true;
}

#ifndef _WIN32
/// @p destPath, if any connection - in this process or another - still has
/// it open; "" if it is free or is not a database at all.
///
/// Windows refuses to delete a file that is open, and settleCorpusFiles
/// relies on that refusal to see the old process still holding the corpus.
/// POSIX unlinks it regardless, and the holder carries on: a connection it
/// opens afterwards makes a fresh -wal beside the NEW corpus, which then
/// reads through it and comes out empty (the 2026-09-23 failure). So ask
/// SQLite, whose locks see every holder: leaving WAL mode needs the
/// database to itself, and so does an exclusive transaction in rollback
/// mode. The database is about to be deleted, so changing its journal
/// mode costs nothing (spec 026).
std::string heldBySomeone(const std::string &destPath)
{
    std::error_code ec;
    if (!std::filesystem::exists(destPath, ec))
    {
        return {};
    }
    try
    {
        SQLite::Database db(destPath, SQLite::OPEN_READWRITE);
        db.exec("PRAGMA busy_timeout=0;");
        // The mode that results: unchanged ("wal") when another connection
        // is open, since SQLite then cannot take the lock it needs.
        const std::string mode = db.execAndGet("PRAGMA journal_mode=DELETE;").getString();
        if (mode != "delete")
        {
            return destPath;
        }
        db.exec("BEGIN EXCLUSIVE;");
        db.exec("COMMIT;");
        return {};
    }
    catch (const SQLite::Exception &e)
    {
        constexpr int32_t kSqliteBusy = 5;   // SQLITE_BUSY
        constexpr int32_t kSqliteLocked = 6; // SQLITE_LOCKED
        const int32_t code = e.getErrorCode() & 0xFF;
        if (code == kSqliteBusy || code == kSqliteLocked)
        {
            return destPath;
        }
        // Not a database, or unreadable: nothing can be holding it as one,
        // and it is about to be removed.
        return {};
    }
}
#endif

} // namespace

std::string pendingCorpusPath(const std::string &destPath)
{
    return destPath + ".pending";
}

PendingCorpusInstall settleCorpusFiles(const std::string &destPath, std::chrono::milliseconds patience)
{
    PendingCorpusInstall result;
    std::error_code ec;

    // An unpack that never finished: the process died between extracting
    // and renaming. Nothing ever resumes one, so it is only debris - up to
    // 913 MB of it.
    {
        const std::string unpack = destPath + ".part";
        const auto bytes = std::filesystem::file_size(unpack, ec);
        if (!ec && std::filesystem::remove(unpack, ec))
        {
            LOG_INFO("Corpus: removed an unfinished unpack, {:.1f} MB\n",
                     static_cast<double>(bytes) / (1024.0 * 1024.0));
        }
        ec.clear();
    }

    const std::string pending = pendingCorpusPath(destPath);
    if (!std::filesystem::exists(pending, ec))
    {
        return result;
    }
    result.attempted = true;
    LOG_INFO("Corpus install: a staged corpus is waiting at {}\n", pending);

    // The old corpus and BOTH of its journals. The journals are the part
    // that matters: a new corpus beside the old database's WAL is read
    // through that WAL, and comes out empty (2026-09-23).
    const std::string doomed[] = {destPath + "-wal", destPath + "-shm", destPath};

    // Retried for `patience`. "Restart now" launches this process first
    // and lets the old one exit second, so for a moment the old one can
    // still be holding these files. Nothing else should be: at this point
    // in startup nothing in THIS process has opened the corpus.
    constexpr auto kStep = std::chrono::milliseconds(250);
    const auto deadline = std::chrono::steady_clock::now() + patience;
    std::string holding;
    for (bool first = true;; first = false)
    {
        if (!first)
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                break;
            }
            std::this_thread::sleep_for(kStep);
        }
        holding.clear();
#ifndef _WIN32
        holding = heldBySomeone(destPath);
        if (!holding.empty())
        {
            continue;
        }
#endif
        for (const auto &path : doomed)
        {
            std::error_code step;
            std::filesystem::remove(path, step);
            if (std::filesystem::exists(path, step))
            {
                holding = path;
            }
        }
        if (holding.empty())
        {
            break;
        }
    }
    if (!holding.empty())
    {
        result.error = "Could not replace the old corpus: " + holding +
                       " is still in use. The download is kept and is installed at the next start.";
        LOG_INFO("Corpus install: {}\n", result.error);
        return result;
    }

    std::filesystem::rename(pending, destPath, ec);
    if (ec || !std::filesystem::exists(destPath, ec))
    {
        result.error = "Could not move the downloaded corpus into place" + (ec ? ": " + ec.message() : std::string());
        LOG_INFO("Corpus install: {}\n", result.error);
        return result;
    }

    LOG_INFO("Corpus install: the staged corpus is now {}\n", destPath);
    // Its version goes with it; an old record would claim the old corpus.
    std::filesystem::remove(destPath + ".version", ec);
    std::filesystem::rename(pending + ".version", destPath + ".version", ec);
    result.ok = true;
    return result;
}

namespace
{
/// `<corpus>.version`: the published version the download installed.
void writeVersionRecord(const std::string &path, const std::string &version)
{
    if (version.empty())
    {
        return;
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << version << '\n';
}
} // namespace

std::string installedCorpusVersion(const std::string &destPath)
{
    std::ifstream in(destPath + ".version");
    std::string version;
    std::getline(in, version);
    while (!version.empty() && (version.back() == '\r' || version.back() == ' '))
    {
        version.pop_back();
    }
    return version;
}

PublishedCorpusInfo readPublishedCorpus(const std::string &manifestUrl)
{
    PublishedCorpusInfo info;
    std::string manifestJson;
    if (!httpGet(manifestUrl, nullptr, &manifestJson, nullptr, info.error))
    {
        info.error = "Could not read " + manifestUrl + ": " + info.error;
        LOG_INFO("Corpus check: {}\n", info.error);
        return info;
    }
    const auto manifest = Anki::parseJson(manifestJson);
    if (!manifest || !manifest->has("version"))
    {
        info.error = "The manifest at " + manifestUrl + " names no version.";
        return info;
    }
    info.version = (*manifest)["version"].asString();
    info.compressedBytes =
        manifest->has("compressed_bytes") ? static_cast<std::uint64_t>((*manifest)["compressed_bytes"].asInt(0)) : 0;
    info.ok = !info.version.empty();
    return info;
}

bool newerCorpusPublished(const std::string &installed, const std::string &published)
{
    if (published.empty())
    {
        return false;
    }
    if (installed.empty())
    {
        return true;
    }
    // Dates: yyyymmdd until 2026-10-02, yyyymmddHHMM since (a second corpus
    // the same day needs a version of its own). The longer is newer, then
    // the larger: a timed version is newer than its day's date.
    return published.size() != installed.size() ? published.size() > installed.size() : published > installed;
}

CorpusFetch fetchPublishedCorpus(const std::string &manifestUrl, const std::string &destPath,
                                 const std::function<void(const std::string &, int32_t)> &progress,
                                 const std::function<bool()> &cancelled, CorpusInstall install)
{
    CorpusFetch result;
    const auto say = [&progress](const std::string &stage, int32_t percent)
    {
        LOG_INFO("Corpus fetch: {} ({}%)\n", stage, percent);
        if (progress)
        {
            progress(stage, percent);
        }
    };

    say("checking", -1);
    std::string manifestJson;
    TransferState state{&progress, &cancelled};
    if (!httpGet(manifestUrl, nullptr, &manifestJson, nullptr, result.error))
    {
        result.error = "Could not read " + manifestUrl + ": " + result.error;
        // Logged, not only returned. This error reached the UI and nothing
        // else, so a user's log showed "checking" and then silence - which
        // is what made a plain certificate failure look like a mystery.
        LOG_INFO("Corpus fetch failed: {}\n", result.error);
        return result;
    }

    const auto manifest = Anki::parseJson(manifestJson);
    if (!manifest || !manifest->has("url") || !manifest->has("sha256"))
    {
        result.error = "The manifest at " + manifestUrl + " is not a corpus manifest.";
        return result;
    }
    const std::string url = (*manifest)["url"].asString();
    const std::string sha = (*manifest)["sha256"].asString();
    // What the finished corpus should weigh. Published since the first
    // manifest; 0 when an older one omits it, and then the size check
    // below falls back to "is it plausibly a database at all".
    const std::uint64_t expectedBytes = manifest->has("uncompressed_bytes")
                                            ? static_cast<std::uint64_t>((*manifest)["uncompressed_bytes"].asInt(0))
                                            : 0;
    result.version = manifest->has("version") ? (*manifest)["version"].asString() : std::string();

    std::error_code ec;
    // The compressed download is pure scratch: needed only until it is
    // unpacked. The Job removes it on every way out of this function, and
    // the startup sweep if this process never gets to the way out. When
    // the platform has no scratch root it falls back to beside the corpus,
    // where it always used to live.
    const Scratch::Job job("corpus");
    const auto archive =
        (job.path().empty() ? std::filesystem::path(destPath).parent_path() : job.path()) / "corpus.download";
    std::filesystem::create_directories(archive.parent_path(), ec);

    {
        std::FILE *out = nullptr;
#ifdef _WIN32
        fopen_s(&out, archive.string().c_str(), "wb");
#else
        out = std::fopen(archive.string().c_str(), "wb");
#endif
        if (out == nullptr)
        {
            result.error = "Cannot write to " + archive.string();
            return result;
        }
        const bool got = httpGet(url, out, nullptr, &state, result.error);
        // The last buffered bytes reach the disk only here: a failed close
        // is a truncated archive, and better named as such than as a
        // checksum mismatch.
        const bool closed = std::fclose(out) == 0;
        if (!got)
        {
            std::filesystem::remove(archive, ec);
            result.error = "Download failed: " + result.error;
            return result;
        }
        if (!closed)
        {
            std::filesystem::remove(archive, ec);
            result.error = "Cannot finish writing " + archive.string();
            return result;
        }
    }

    // Before decompressing, not after: a truncated database opens happily
    // and fails somewhere unrelated hours later.
    say("verifying", -1);
    if (!Update::verifyFileSha256(archive.string(), sha))
    {
        std::filesystem::remove(archive, ec);
        result.error = "The download did not match the checksum the site published.";
        return result;
    }

    say("unpacking", -1);
    const auto staged = std::filesystem::path(destPath).string() + ".part";
    // Whatever happens below, the unpack does not outlive this call. On
    // success it has been renamed away and there is nothing to remove; on
    // any failure - early return or exception - it goes. It used to be
    // kept "for the next attempt", which never looked at it.
    struct RemoveOnExit
    {
        std::string path;
        ~RemoveOnExit()
        {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
    } unpackGuard{staged};
    {
        ArchiveExtractor extractor(ArchiveFormat::GZ, archive.string());
        if (!extractor.extract(staged))
        {
            std::filesystem::remove(archive, ec);
            std::filesystem::remove(staged, ec);
            result.error = "Could not unpack the downloaded corpus.";
            return result;
        }
    }

    // What the corpus should weigh, and whether this file does. Used on the
    // staged file below and on the installed one at the end: an install
    // that "succeeds" is not evidence, the file is.
    const auto plausible = [expectedBytes](const std::string &path, std::uint64_t &actual) -> bool
    {
        std::error_code sizeEc;
        actual = std::uint64_t{std::filesystem::file_size(path, sizeEc)};
        if (sizeEc)
        {
            return false;
        }
        // 8192 bytes of empty database is not a corpus whatever the
        // manifest says, and an old manifest may say nothing.
        if (actual < 1024ull * 1024ull)
        {
            return false;
        }
        return expectedBytes == 0 || actual == expectedBytes;
    };

    if (install == CorpusInstall::AtNextStart)
    {
        // Never touch the live corpus. Stage beside it; the next start puts
        // it in place before anything has it open. See CorpusInstall.
        say("staging", -1);
        std::uint64_t actual = 0;
        if (!plausible(staged, actual))
        {
            std::filesystem::remove(staged, ec);
            std::filesystem::remove(archive, ec);
            result.error = "The downloaded corpus unpacked to the wrong size. Try again.";
            LOG_INFO("Corpus fetch: staged file is {} bytes, expected {}\n", actual, expectedBytes);
            return result;
        }
        const std::string pending = pendingCorpusPath(destPath);
        std::filesystem::remove(pending, ec);
        std::filesystem::rename(staged, pending, ec);
        if (ec || !std::filesystem::exists(pending, ec))
        {
            result.error = "The corpus was downloaded but could not be saved for installing.";
            LOG_INFO("Corpus fetch: staging rename failed: {}\n", ec.message());
            return result;
        }
        std::filesystem::remove(archive, ec);
        writeVersionRecord(pending + ".version", result.version);
        LOG_INFO("Corpus fetch: staged at {}; installed at the next start\n", pending);
        say("ready", 100);
        result.ok = true;
        result.pending = true;
        result.path = pending;
        return result;
    }

    // Only a complete, verified corpus ever takes the real name.
    //
    // Replacing it is the step that actually failed in the field: the
    // shell polls the corpus with SQLite while this runs, so the
    // destination can be open at the moment we try to replace it, and the
    // rename fails with a sharing violation. Retry briefly rather than
    // throwing away a download that is already verified on disk, and fall
    // back to copying the bytes if the rename simply will not happen.
    say("installing", -1);
    for (const char *suffix : {"-wal", "-shm"})
    {
        std::filesystem::remove(destPath + suffix, ec); // stale journals of the old corpus
    }

    bool installed = false;
    std::string lastFailure;
    // Thirty attempts over fifteen seconds, not three: the likeliest thing
    // holding a freshly written 195 MB file on a user's machine is the
    // antivirus scanning it, and that takes far longer than a moment.
    for (int32_t attempt = 0; attempt < 30; ++attempt)
    {
        if (attempt > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            say("installing_retry", -1);
        }
        std::error_code step;
        std::filesystem::remove(destPath, step);
        std::filesystem::rename(staged, destPath, step);
        if (!step)
        {
            installed = true;
            break;
        }
        // ec.message() here has produced "The operation completed
        // successfully", which tells a user nothing and is worse than
        // saying plainly that the file was busy.
        lastFailure = step.message();
    }

    if (!installed)
    {
        std::error_code copyErr;
        std::filesystem::copy_file(staged, destPath, std::filesystem::copy_options::overwrite_existing, copyErr);
        if (!copyErr)
        {
            installed = true;
            std::filesystem::remove(staged, ec);
        }
        else
        {
            lastFailure = copyErr.message();
        }
    }

    if (!installed)
    {
        result.error = "Downloaded and checked, but the corpus file could not be replaced - "
                       "something else on this machine has it open. Close the application's "
                       "other windows and press Download again.";
        if (!lastFailure.empty() && lastFailure.find("successfully") == std::string::npos)
        {
            result.error += "\n(" + lastFailure + ")";
        }
        LOG_INFO("Corpus fetch: install failed ({})\n", lastFailure);
        return result;
    }

    // ── Did the bytes actually land? ──────────────────────────────────
    //
    // Everything above succeeded by its own report: the rename returned no
    // error, or the copy did. Neither is evidence. With the application
    // holding this database open, the replace above has been observed to
    // report success and leave the previous file exactly where it was -
    // 8192 bytes of empty corpus, under a progress bar reading 100%. The
    // screen then told the user every dictionary was still missing, which
    // is true, unexplained, and looks like the download lying.
    //
    // So the last word goes to the file. The staged copy is kept when this
    // fails: it is downloaded and verified, and the next attempt - after a
    // restart, with nothing holding the corpus - can use it.
    {
        std::uint64_t actual = 0;
        if (!plausible(destPath, actual))
        {
            result.error = "The corpus was downloaded and checked, but it could not be put in place - "
                           "something on this machine still has the old one open. Restart KaiwaLens "
                           "and try again.";
            LOG_INFO("Corpus fetch: install reported success but {} is {} bytes, expected {}\n", destPath, actual,
                     expectedBytes);
            return result;
        }
    }

    std::filesystem::remove(archive, ec);
    writeVersionRecord(destPath + ".version", result.version);

    say("ready", 100);
    result.ok = true;
    result.path = destPath;
    return result;
}

} // namespace DictManagement
