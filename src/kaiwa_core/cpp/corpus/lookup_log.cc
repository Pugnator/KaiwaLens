/**
 * @file lookup_log.cc
 * @brief Storage for the user's lookup history (#368).
 */

#include "lookup_log.hh"
#include "logger/log.hpp"
#include "settings/manager.hh"

#include <cstdint>
#include <SQLiteCpp/SQLiteCpp.h>

#include <memory>

namespace Notes
{

namespace
{
/// Re-hovering the same card is one meeting, not five. Ten minutes is long
/// enough to merge one reading session's jitter and short enough that
/// meeting the word again in the next episode still counts.
constexpr std::time_t kDebounceSeconds = std::time_t{10} * 60;
} // namespace

struct LookupLog::Impl
{
    std::unique_ptr<SQLite::Database> db;
};

LookupLog::LookupLog() : impl_(std::make_unique<Impl>())
{
    try
    {
        impl_->db = std::make_unique<SQLite::Database>(Settings::getUserDatabasePath(),
                                                       SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        // UserNotes writes here too, from its own connection: wait for its
        // lock rather than fail with SQLITE_BUSY.
        impl_->db->setBusyTimeout(2000);
        // Same pragmas UserNotes runs on this database: WAL keeps the
        // worker's writes from blocking the card's reads.
        impl_->db->exec("PRAGMA main.journal_mode=WAL;"
                        "PRAGMA wal_autocheckpoint=1000;"
                        "PRAGMA main.temp_store=MEMORY;");
        impl_->db->exec("CREATE TABLE IF NOT EXISTS lookup_log ("
                        "  ID INTEGER PRIMARY KEY AUTOINCREMENT,"
                        "  word TEXT NOT NULL,"
                        "  context TEXT,"
                        "  at INTEGER NOT NULL);"
                        "CREATE INDEX IF NOT EXISTS idx_lookup_word ON lookup_log(word);"
                        "CREATE INDEX IF NOT EXISTS idx_lookup_at ON lookup_log(at);");
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("LookupLog: storage unavailable: {}\n", e.what());
        impl_->db.reset();
    }
}

LookupLog::~LookupLog() = default;

bool LookupLog::record(const std::string &word, const std::string &context)
{
    if (impl_->db == nullptr || word.empty())
    {
        return false;
    }
    try
    {
        const auto now = std::time(nullptr);
        {
            SQLite::Statement last(*impl_->db, "SELECT MAX(at) FROM lookup_log WHERE word=?;");
            last.bind(1, word);
            if (last.executeStep() && !last.getColumn(0).isNull() &&
                now - std::time_t{last.getColumn(0).getInt64()} < kDebounceSeconds)
            {
                return false; // the same reading moment, not a new meeting
            }
        }
        SQLite::Statement insert(*impl_->db, "INSERT INTO lookup_log (word, context, at) VALUES (?, ?, ?);");
        insert.bind(1, word);
        insert.bind(2, context);
        insert.bind(3, static_cast<int64_t>(now));
        insert.exec();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("LookupLog::record: {}\n", e.what());
        return false;
    }
}

LookupStats LookupLog::stats(const std::string &word) const
{
    LookupStats out;
    if (impl_->db == nullptr || word.empty())
    {
        return out;
    }
    try
    {
        SQLite::Statement q(*impl_->db, "SELECT COUNT(*), COUNT(DISTINCT date(at, 'unixepoch', 'localtime')), "
                                        "MIN(at), MAX(at) FROM lookup_log WHERE word=?;");
        q.bind(1, word);
        if (q.executeStep() && q.getColumn(0).getInt() > 0)
        {
            out.count = q.getColumn(0).getInt();
            out.distinctDays = q.getColumn(1).getInt();
            out.firstSeen = std::time_t{q.getColumn(2).getInt64()};
            out.lastSeen = std::time_t{q.getColumn(3).getInt64()};

            SQLite::Statement ctx(*impl_->db, "SELECT context FROM lookup_log WHERE word=? ORDER BY at DESC LIMIT 1;");
            ctx.bind(1, word);
            if (ctx.executeStep())
            {
                out.lastContext = ctx.getColumn(0).getString();
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("LookupLog::stats: {}\n", e.what());
    }
    return out;
}

std::vector<FrequentLookup> LookupLog::mostLookedUp(int32_t limit) const
{
    std::vector<FrequentLookup> out;
    if (impl_->db == nullptr || limit <= 0)
    {
        return out;
    }
    try
    {
        SQLite::Statement q(*impl_->db, "SELECT word, COUNT(*) c, MAX(at) FROM lookup_log "
                                        "GROUP BY word ORDER BY c DESC, MAX(at) DESC LIMIT ?;");
        q.bind(1, limit);
        while (q.executeStep())
        {
            out.push_back(FrequentLookup{q.getColumn(0).getString(), q.getColumn(1).getInt(),
                                         std::time_t{q.getColumn(2).getInt64()}});
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("LookupLog::mostLookedUp: {}\n", e.what());
    }
    return out;
}

std::vector<FrequentLookup> LookupLog::recent(int32_t limit) const
{
    std::vector<FrequentLookup> out;
    if (impl_->db == nullptr || limit <= 0)
    {
        return out;
    }
    try
    {
        SQLite::Statement q(*impl_->db, "SELECT word, 1, at FROM lookup_log ORDER BY at DESC LIMIT ?;");
        q.bind(1, limit);
        while (q.executeStep())
        {
            out.push_back(FrequentLookup{q.getColumn(0).getString(), q.getColumn(1).getInt(),
                                         std::time_t{q.getColumn(2).getInt64()}});
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("LookupLog::recent: {}\n", e.what());
    }
    return out;
}

} // namespace Notes
