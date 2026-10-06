/**
 * @file engine_tables.cc
 * @brief The engine's tables, shipped inside the corpus (spec 038 US3,
 * contracts/engine-tables.md).
 */

#include "dicts/engine_tables.hh"

#include "nihongo/search/impl/jmdict_surfaces.hh"
#include "nihongo/unidic_search.hh"

#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <exception>
#include <format>
#include <map>
#include <set>
#include <sstream>
#include <string>

namespace DictManagement::EngineTables
{
namespace
{
/// The tables the engine tables are derived from, each with the highest
/// rowid it had when they were: an import replaces a table's rows, and its
/// highest rowid with them.
constexpr std::array<std::string_view, 3> kSources = {"UniDic", "KanjiElement", "ReadElement"};

bool tableExists(SQLite::Database &db, std::string_view table)
{
    SQLite::Statement q(db, "SELECT EXISTS(SELECT 1 FROM sqlite_master WHERE type='table' AND name=?);");
    q.bind(1, std::string(table));
    return q.executeStep() && q.getColumn(0).getInt() != 0;
}

std::int64_t highestRowid(SQLite::Database &db, std::string_view table)
{
    if (!tableExists(db, table))
    {
        return 0;
    }
    SQLite::Statement q(db, std::format("SELECT COALESCE(MAX(rowid), 0) FROM \"{}\";", table));
    return q.executeStep() ? q.getColumn(0).getInt64() : 0;
}

bool hasRows(SQLite::Database &db, std::string_view table)
{
    if (!tableExists(db, table))
    {
        return false;
    }
    SQLite::Statement q(db, std::format("SELECT EXISTS(SELECT 1 FROM \"{}\");", table));
    return q.executeStep() && q.getColumn(0).getInt() != 0;
}

/// The manifest as written: `key=value` lines.
std::string manifestText(SQLite::Database &db)
{
    std::string out = std::format("format={}\n", kFormat);
    for (const auto table : kSources)
    {
        out += std::format("{}={}\n", table, highestRowid(db, table));
    }
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    out += std::format("built={:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z\n", utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                       utc.tm_hour, utc.tm_min, utc.tm_sec);
    return out;
}

std::map<std::string, std::string> parseManifest(const std::string &text)
{
    std::map<std::string, std::string> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
    {
        if (const auto eq = line.find('='); eq != std::string::npos)
        {
            out[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }
    return out;
}

std::set<std::string> rowNames(SQLite::Database &db)
{
    std::set<std::string> names;
    SQLite::Statement q(db, "SELECT name FROM EngineTables;");
    while (q.executeStep())
    {
        names.insert(q.getColumn(0).getString());
    }
    return names;
}
} // namespace

bool needed(SQLite::Database &db)
{
    try
    {
        return hasRows(db, "UniDic") || hasRows(db, "KanjiElement");
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("EngineTables::needed", e);
        return false;
    }
}

std::optional<std::string> read(SQLite::Database &db, std::string_view name)
{
    try
    {
        if (!tableExists(db, "EngineTables"))
        {
            return std::nullopt;
        }
        SQLite::Statement q(db, "SELECT bytes FROM EngineTables WHERE name=?;");
        q.bind(1, std::string(name));
        if (!q.executeStep())
        {
            return std::nullopt;
        }
        const SQLite::Column column = q.getColumn(0);
        return std::string(static_cast<const char *>(column.getBlob()), static_cast<std::size_t>(column.getBytes()));
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("EngineTables::read", e);
        return std::nullopt;
    }
}

std::string whyUnusable(SQLite::Database &db)
{
    try
    {
        if (!tableExists(db, "EngineTables"))
        {
            return "the corpus has no engine tables";
        }
        const auto names = rowNames(db);
        for (const auto name : {kManifest, kUniDicSurfaces, kJmdictSurfaces})
        {
            if (!names.contains(std::string(name)))
            {
                return std::format("the corpus's engine tables lack {}", name);
            }
        }
        const auto manifest = parseManifest(read(db, kManifest).value_or(""));
        if (const auto it = manifest.find("format"); it == manifest.end() || it->second != std::to_string(kFormat))
        {
            return "the corpus's engine tables are of another format";
        }
        for (const auto table : kSources)
        {
            const auto it = manifest.find(std::string(table));
            if (it == manifest.end() || it->second != std::to_string(highestRowid(db, table)))
            {
                return std::format("the dictionaries changed since the engine tables were derived ({})", table);
            }
        }
        return {};
    }
    catch (const SQLite::Exception &e)
    {
        return std::string("the corpus's engine tables cannot be read: ") + e.what();
    }
}

bool derive(SQLite::Database &db, std::string &why)
{
    RECORD_CALL();
    const auto t0 = std::chrono::steady_clock::now();
    try
    {
        const std::string unidic = Search::UniDicSearch::deriveSurfaceTable(db);
        const std::string jmdict = Search::JmdictSurfaces::derive(db);
        const std::string manifest = manifestText(db);

        SQLite::Transaction tx(db);
        db.exec("CREATE TABLE IF NOT EXISTS EngineTables(name TEXT PRIMARY KEY, version INTEGER NOT NULL, "
                "built TEXT NOT NULL, bytes BLOB NOT NULL);");
        db.exec("DELETE FROM EngineTables;");
        SQLite::Statement insert(db, "INSERT INTO EngineTables(name, version, built, bytes) VALUES(?, ?, ?, ?);");
        const std::string built = parseManifest(manifest)["built"];
        const auto put = [&](std::string_view name, const std::string &bytes)
        {
            insert.reset();
            insert.bind(1, std::string(name));
            insert.bind(2, kFormat);
            insert.bind(3, built);
            insert.bind(4, bytes.data(), static_cast<int32_t>(bytes.size()));
            insert.exec();
        };
        put(kManifest, manifest);
        put(kUniDicSurfaces, unidic);
        put(kJmdictSurfaces, jmdict);
        tx.commit();

        // Read back what was written, as the engine will.
        if (const std::string fault = whyUnusable(db); !fault.empty())
        {
            why = fault;
            return false;
        }
        if (const auto blob = read(db, kJmdictSurfaces); blob && !blob->empty())
        {
            (void)Search::JmdictSurfaces::fromBlob(*blob);
        }
        LOG_INFO("Engine tables: unidic.surfaces {} KB, jmdict.surfaces {} KB, derived in {} ms\n",
                 unidic.size() / 1024, jmdict.size() / 1024,
                 std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
        return true;
    }
    catch (const std::exception &e)
    {
        why = e.what();
        LOG_ERROR("Engine tables: not derived: {}\n", why);
        return false;
    }
}

std::string corpusRefusal(const std::string &path)
{
    try
    {
        SQLite::Database db(path, SQLite::OPEN_READONLY);
        if (!needed(db))
        {
            return {};
        }
        return whyUnusable(db);
    }
    catch (const SQLite::Exception &e)
    {
        return std::string("the corpus cannot be opened: ") + e.what();
    }
}

std::string refusalMessage(const std::string &reason)
{
    return reason + ". This KaiwaLens needs a newer corpus: take the one the update window offers "
                    "(or kaiwa_cli dict fetch-corpus); for a corpus built here, run kaiwa_cli dict derive-tables.";
}
} // namespace DictManagement::EngineTables
