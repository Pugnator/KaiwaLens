#include <cstdint>
#include <string_view>
#include <stdexcept>
#include <utility>
#include <array>
#include <random>
#include <chrono>
#include <thread>
#include "corpus_base.hh"
#include "dicts/tatoeba_substring.hh"
#include "dict_mgmt.hh"
#include "util/compiler.hh"
#include "settings/manager.hh"
#include "base_dict_compiler.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "metrics/sql_trace.hh"
#include <SQLiteCpp/SQLiteCpp.h>
#include <SQLiteCpp/Backup.h>
#include "../sqlite3/sqlite3.h"
#include <filesystem>
#include <format>

namespace Nihongo
{
constexpr size_t DATABASE_BUSY_TIMEOUT = 10000;

namespace
{
std::string quoteIdentifier(const std::string &name)
{
    RECORD_CALL();
    std::string quoted = "\"";
    for (const char c : name)
    {
        quoted += c;
        if (c == '"')
        {
            quoted += c;
        }
    }
    return quoted + "\"";
}

bool hasRowidIdKey(SQLite::Database &db, const std::string &table)
{
    RECORD_CALL();
    SQLite::Statement shape(db, "SELECT EXISTS(SELECT 1 FROM pragma_table_info(?1,'main') "
                                "WHERE lower(name)='id' AND upper(type)='INTEGER' AND pk=1) "
                                "AND (SELECT COUNT(*) FROM pragma_table_info(?1,'main') WHERE pk>0)=1 "
                                "AND NOT EXISTS(SELECT 1 FROM pragma_index_list(?1,'main') WHERE origin='pk');");
    shape.bind(1, table);
    return shape.executeStep() && shape.getColumn(0).getInt() != 0;
}

bool isOwnedIdIndex(SQLite::Database &db, const std::string &table, const std::string &index)
{
    RECORD_CALL();
    SQLite::Statement shape(db, "SELECT EXISTS(SELECT 1 FROM pragma_index_list(?1,'main') "
                                "WHERE name=?2 AND origin='c' AND \"unique\"=0 AND partial=0) "
                                "AND (SELECT COUNT(*) FROM pragma_index_xinfo(?2,'main') WHERE key=1)=1 "
                                "AND EXISTS(SELECT 1 FROM pragma_index_xinfo(?2,'main') WHERE key=1 "
                                "AND lower(name)='id' AND coll='BINARY' AND desc=0);");
    shape.bind(1, table);
    shape.bind(2, index);
    return shape.executeStep() && shape.getColumn(0).getInt() != 0;
}

void ensureTatoebaExactSentenceIndex(SQLite::Database &db)
{
    RECORD_CALL();
    if (TatoebaSubstring::exactSentenceIndexReady(db))
    {
        return;
    }
    if (db.execAndGet("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND "
                      "name IN ('TatoebaJPNExamples','TatoebaJPNENGLinks');")
                .getInt() != 2 ||
        db.execAndGet("SELECT EXISTS(SELECT 1 FROM pragma_table_info('TatoebaJPNExamples') "
                      "WHERE lower(name)='id' AND upper(type) LIKE '%INT%');")
                .getInt() == 0 ||
        db.execAndGet("SELECT EXISTS(SELECT 1 FROM TatoebaJPNExamples WHERE typeof(ID)<>'integer');").getInt() != 0)
    {
        return; // Numeric access is redundant only for this validated ID shape.
    }
    const auto start = std::chrono::steady_clock::now();
    SQLite::Transaction transaction(db);
    db.exec("CREATE TABLE IF NOT EXISTS TatoebaSubstringState(name TEXT PRIMARY KEY) WITHOUT ROWID;"
            "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnexamples_exact ON TatoebaJPNExamples(example,ID);"
            "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnenglinks_jpnid_numeric "
            "ON TatoebaJPNENGLinks(CAST(JPNID AS NUMERIC));"
            "DROP TRIGGER IF EXISTS TatoebaJPNExact_insert;"
            "DROP TRIGGER IF EXISTS TatoebaJPNExact_update;"
            "CREATE TRIGGER TatoebaJPNExact_insert AFTER INSERT ON TatoebaJPNExamples "
            "WHEN typeof(new.ID)<>'integer' BEGIN DELETE FROM TatoebaSubstringState WHERE name='TatoebaJPNExact'; END;"
            "CREATE TRIGGER TatoebaJPNExact_update AFTER UPDATE OF ID ON TatoebaJPNExamples "
            "WHEN typeof(new.ID)<>'integer' BEGIN DELETE FROM TatoebaSubstringState WHERE name='TatoebaJPNExact'; END;"
            "INSERT OR IGNORE INTO TatoebaSubstringState VALUES('TatoebaJPNExact');");
    transaction.commit();
    LOG_INFO("ensureIndexes: prepared exact Tatoeba lookup in {} ms\n",
             std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}
void ensureTatoebaWordIndex(SQLite::Database &db, bool reading)
{
    RECORD_CALL();
    if (TatoebaSubstring::wordIndexReady(db, reading))
    {
        return;
    }
    const std::string column = reading ? "reading" : "plain_form";
    const std::string name = reading ? "TatoebaReadings" : "TatoebaPlainForms";
    SQLite::Statement shape(db, "SELECT EXISTS(SELECT 1 FROM pragma_table_info('TatoebaIndices') "
                                "WHERE name=? AND upper(type)='TEXT');");
    shape.bind(1, column);
    if (!shape.executeStep() || shape.getColumn(0).getInt() == 0)
    {
        return;
    }
    shape.reset();
    if (db.execAndGet("SELECT EXISTS(SELECT 1 FROM TatoebaIndices WHERE " + column + " IS NOT NULL AND typeof(" +
                      column + ")<>'text');")
            .getInt() != 0)
    {
        return;
    }
    SQLite::Transaction transaction(db);
    db.exec("CREATE TABLE IF NOT EXISTS TatoebaSubstringState(name TEXT PRIMARY KEY) WITHOUT ROWID;");
    db.exec("DROP TRIGGER IF EXISTS " + name + "_insert; DROP TRIGGER IF EXISTS " + name +
            "_update; DROP TABLE IF EXISTS " + name + ";");
    db.exec("CREATE TABLE " + name + "(value TEXT PRIMARY KEY) WITHOUT ROWID;");
    db.exec("INSERT OR IGNORE INTO " + name + " SELECT " + column + " FROM TatoebaIndices WHERE " + column +
            " IS NOT NULL GROUP BY " + column + " COLLATE BINARY;");
    db.exec("CREATE INDEX " + name + "_like ON " + name + "(value COLLATE NOCASE);");
    for (const std::string event : {"INSERT", "UPDATE"})
    {
        db.exec("CREATE TRIGGER " + name + (event == "INSERT" ? "_insert" : "_update") + " AFTER " + event +
                " ON TatoebaIndices BEGIN INSERT OR IGNORE INTO " + name + "(value) SELECT new." + column +
                " WHERE typeof(new." + column + ")='text'; DELETE FROM TatoebaSubstringState WHERE name='" + name +
                "' AND new." + column + " IS NOT NULL AND typeof(new." + column + ")<>'text'; END;");
    }
    db.exec("INSERT OR IGNORE INTO TatoebaSubstringState VALUES('" + name + "');");
    transaction.commit();
}
void ensureTatoebaWrittenForms(SQLite::Database &db)
{
    RECORD_CALL();
    SQLite::Statement source(
        db, "SELECT EXISTS(SELECT 1 FROM sqlite_master WHERE type='table' AND name='TatoebaIndices');");
    if (!source.executeStep() || source.getColumn(0).getInt() == 0)
    {
        return;
    }
    SQLite::Statement ready(db, TatoebaSubstring::ReadySQL);
    if (ready.executeStep() && ready.getColumn(0).getInt() != 0)
    {
        return;
    }
    // Finish schema reads before writing the transaction's DDL.
    source.reset();
    ready.reset();
    const auto start = std::chrono::steady_clock::now();
    SQLite::Transaction transaction(db);
    db.exec("DROP TRIGGER IF EXISTS tatoeba_written_forms_insert;"
            "DROP TRIGGER IF EXISTS tatoeba_written_forms_update;"
            "DROP TABLE IF EXISTS TatoebaWrittenForms;"
            "CREATE TABLE TatoebaWrittenForms(value TEXT PRIMARY KEY) WITHOUT ROWID;"
            "INSERT OR IGNORE INTO TatoebaWrittenForms SELECT as_written FROM TatoebaIndices "
            "WHERE as_written IS NOT NULL GROUP BY as_written;"
            "CREATE TRIGGER tatoeba_written_forms_insert AFTER INSERT ON TatoebaIndices "
            "WHEN new.as_written IS NOT NULL BEGIN "
            "INSERT INTO TatoebaWrittenForms(value) SELECT new.as_written WHERE NOT EXISTS (SELECT 1 FROM "
            "TatoebaWrittenForms WHERE value=new.as_written); END;"
            "CREATE TRIGGER tatoeba_written_forms_update AFTER UPDATE OF as_written ON TatoebaIndices "
            "WHEN new.as_written IS NOT NULL BEGIN "
            "INSERT INTO TatoebaWrittenForms(value) SELECT new.as_written WHERE NOT EXISTS (SELECT 1 FROM "
            "TatoebaWrittenForms WHERE value=new.as_written); END;");
    // Deleted/old spellings may remain: they only cause an empty indexed
    // probe. Matching rows and flags always come from the live source table.
    transaction.commit();
    LOG_INFO("ensureIndexes: built TatoebaWrittenForms in {} ms\n",
             std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}
void ensureTatoebaSentenceIndex(SQLite::Database &db, bool english)
{
    RECORD_CALL();
    const std::string source = english ? "TatoebaENGExamples" : "TatoebaJPNExamples";
    const std::string name = english ? "TatoebaENGSubstrings" : "TatoebaJPNSubstrings";
    SQLite::Statement present(db, "SELECT EXISTS(SELECT 1 FROM sqlite_master WHERE type='table' AND name=?);");
    present.bind(1, source);
    if (!present.executeStep() || present.getColumn(0).getInt() == 0)
    {
        return;
    }
    present.reset();
    if (TatoebaSubstring::sentenceIndexReady(db, english))
    {
        return;
    }
    if (english &&
        db.execAndGet("SELECT EXISTS(SELECT 1 FROM TatoebaENGExamples WHERE typeof(ID)<>'integer');").getInt() != 0)
    {
        // The numeric link expression is redundant only for integer source
        // IDs. A nonstandard corpus keeps the original join and scan.
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    SQLite::Transaction transaction(db);
    db.exec("CREATE TABLE IF NOT EXISTS TatoebaSubstringState(name TEXT PRIMARY KEY) WITHOUT ROWID;");
    db.exec(std::format("DROP TABLE IF EXISTS {};", name));
    db.exec(std::format("CREATE VIRTUAL TABLE {} USING fts5(example,content='{}',content_rowid='rowid',"
                        "tokenize='trigram',detail=none,columnsize=0);",
                        name, source));
    if (english)
    {
        // Index only translations the consumers can return. Content comes
        // directly from the source table, so each FTS candidate costs one
        // rowid lookup rather than re-evaluating a filtered content view.
        db.exec(std::format("INSERT INTO {}(rowid,example) SELECT rowid,example FROM {} "
                            "WHERE ID IN (SELECT ENGID FROM TatoebaJPNENGLinks);",
                            name, source));
    }
    else
    {
        db.exec(std::format("INSERT INTO {}({}) VALUES('rebuild');", name, name));
    }
    // Corpus tables are imported in batches. Invalidate rather than applying
    // incremental FTS edits: this also handles REPLACE with recursive triggers
    // disabled. Searches scan live data until the next ensureIndexes rebuild.
    for (const std::string event : {"INSERT", "UPDATE", "DELETE"})
    {
        const std::string suffix = event == "INSERT" ? "insert" : event == "UPDATE" ? "update" : "delete";
        for (int links = 0; links <= (english ? 1 : 0); ++links)
        {
            const std::string trigger = name + (links ? "_links_" : "_") + suffix;
            db.exec(std::format("DROP TRIGGER IF EXISTS {}; CREATE TRIGGER {} AFTER {} ON {} "
                                "WHEN EXISTS(SELECT 1 FROM TatoebaSubstringState WHERE name='{}') BEGIN "
                                "DELETE FROM TatoebaSubstringState WHERE name='{}'; END;",
                                trigger, trigger, event, links ? "TatoebaJPNENGLinks" : source, name, name));
        }
    }
    db.exec(std::format("INSERT OR IGNORE INTO TatoebaSubstringState VALUES('{}');", name));
    transaction.commit();
    LOG_INFO("ensureIndexes: built {} in {} ms\n", name,
             std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

bool isTatoebaDerivedTable(const std::string &name)
{
    RECORD_CALL();
    return name == "TatoebaWrittenForms" || name == "TatoebaSubstringState" || name == "TatoebaReadings" ||
           name == "TatoebaPlainForms" || name.starts_with("TatoebaJPNSubstrings") ||
           name.starts_with("TatoebaENGSubstrings");
}
} // namespace

CorpusAccessPoint::CorpusAccessPoint(const std::string &dictFile)
{
    RECORD_CALL();
    try
    {
        LOG_DEBUG("Creating the database '{}'\n", dictFile.empty() ? Settings::getMainDatabasePath() : dictFile);
        db = std::make_shared<SQLite::Database>(dictFile.empty() ? Settings::getMainDatabasePath() : dictFile,
                                                SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE | SQLite::OPEN_FULLMUTEX,
                                                DATABASE_BUSY_TIMEOUT);
        Kaiwa::Metrics::installSqlTrace(db->getHandle());
        db->exec(SQL_OPTIONS);

        // IF NOT EXISTS: this runs on EVERY connection, against a corpus
        // that already has the table, so it threw and was caught every
        // time. Cheap in itself, but it put a "SQLite exception" line in
        // the log per connection per launch — and a log that cries wolf is
        // where a real exception goes unnoticed.
        db->exec(SQLBuilder::CreateTableQuery(TableName::GlobalEvents, /*ifNotExists=*/true));
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("SQLite exception: {} at {} {}:{}\n", e.what(), KAIWA_PRETTY_FUNCTION, __FILE__, __LINE__);
    }
}

void CorpusAccessPoint::dropAll()
{
    RECORD_CALL();
    try
    {
        std::string dropTableQuery;
        SQLite::Statement queryList(*db, "SELECT name FROM sqlite_master WHERE type='table'");
        while (queryList.executeStep())
        {
            std::string tableName = queryList.getColumn(0).getText();
            if (tableName == "sqlite_sequence")
            {
                continue;
            }

            LOG_DEBUG("Dropping table {}...\n", tableName);

            std::string dropQuery = "DROP TABLE IF EXISTS " + tableName + ";";
            dropTableQuery += dropQuery;
        }
        queryList.reset();
        LOG_DEBUG("Drop query {}\n", dropTableQuery);
        db->exec(dropTableQuery);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to drop all tables: {} {}:{}\n", e.what(), __FUNCTION__, __LINE__);
    }
}

void CorpusAccessPoint::vacuum()
{
    RECORD_CALL();
    LOG_DEBUG("Vacuuming the database\n");
    if (!db)
    {
        LOG_DEBUG("Database is not initialized\n");
        return;
    }
    try
    {
        db->exec(Nihongo::SQL_VACUUM);
        db->exec(Nihongo::SQL_CHECKPOINT);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to vacuum the database: {} {}:{}\n", e.what(), __FUNCTION__, __LINE__);
    }
}

bool CorpusAccessPoint::mergeDatabase(const std::string &dictFile)
{
    RECORD_CALL();
    LOG_DEBUG("Merging the database {}\n", dictFile);
    if (!db)
    {
        LOG_DEBUG("Database is not initialized\n");
        return false;
    }
    bool result = false;
    bool attached = false;
    try
    {
        // Check existence/readability without creating a missing import file.
        SQLite::Database external(dictFile, SQLite::OPEN_READONLY);
        {
            SQLite::Statement attachStmt(*db, "ATTACH DATABASE ? AS external;");
            attachStmt.bind(1, dictFile);
            attachStmt.exec();
            attached = true;
        }
        SQLite::Transaction transaction(*db);
        std::vector<std::pair<std::string, std::string>> tables;
        {
            // Read schema and rows through the same attached snapshot. Finish
            // schema readers before replacement DDL invalidates statements.
            SQLite::Statement queryList(*db, "SELECT name,sql FROM external.sqlite_master "
                                             "WHERE type='table' ORDER BY rowid;");
            while (queryList.executeStep())
            {
                const auto name = queryList.getColumn(0).getString();
                if (name.starts_with("sqlite_") || isTatoebaDerivedTable(name))
                {
                    continue;
                }
                const auto sql = queryList.getColumn(1).getString();
                if (!sql.starts_with("CREATE TABLE "))
                {
                    throw std::runtime_error("Unsupported import table schema: " + name);
                }
                tables.emplace_back(name, sql);
            }
        }
        const bool hasSequence = db->execAndGet("SELECT EXISTS(SELECT 1 FROM external.sqlite_master "
                                                "WHERE name='sqlite_sequence' AND type='table');")
                                     .getInt() != 0;
        for (const auto &[name, sql] : tables)
        {
            LOG_DEBUG("Merging table {}...\n", name);
            const auto quoted = quoteIdentifier(name);
            std::string columns;
            {
                SQLite::Statement info(*db, "SELECT name FROM pragma_table_xinfo(?, 'external') "
                                            "WHERE hidden=0 ORDER BY cid;");
                info.bind(1, name);
                while (info.executeStep())
                {
                    if (!columns.empty())
                    {
                        columns += ',';
                    }
                    columns += quoteIdentifier(info.getColumn(0).getString());
                }
            }
            db->exec("DROP TABLE IF EXISTS main." + quoted + ";");
            // sqlite_schema normalizes away the source schema qualifier.
            // Replaying its single CREATE TABLE preserves keys, defaults,
            // collations, generated columns and STRICT/WITHOUT ROWID options.
            SQLite::Statement create(*db, sql);
            create.exec();
            db->exec("INSERT OR ABORT INTO main." + quoted + "(" + columns + ") SELECT " + columns + " FROM external." +
                     quoted + ";");
            if (hasSequence)
            {
                SQLite::Statement sequence(*db, "SELECT seq FROM external.sqlite_sequence WHERE name=?;");
                sequence.bind(1, name);
                if (sequence.executeStep())
                {
                    // INSERT restores max(ID), but a deleted high ID must
                    // still remain unavailable to future AUTOINCREMENT rows.
                    const auto high = sequence.getColumn(0).getInt64();
                    SQLite::Statement update(*db, "UPDATE main.sqlite_sequence SET seq=MAX(seq,?) WHERE name=?;");
                    update.bind(1, high);
                    update.bind(2, name);
                    update.exec();
                    SQLite::Statement insert(*db, "INSERT INTO main.sqlite_sequence(name,seq) SELECT ?,? "
                                                  "WHERE NOT EXISTS(SELECT 1 FROM main.sqlite_sequence WHERE name=?);");
                    insert.bind(1, name);
                    insert.bind(2, high);
                    insert.bind(3, name);
                    insert.exec();
                }
            }
        }
        transaction.commit();
        result = true;
    }
    catch (const std::exception &e)
    {
        LOG_DEBUG("Failed to merge database {}: {} {}:{}\n", dictFile, e.what(), __FUNCTION__, __LINE__);
    }
    if (attached)
    {
        try
        {
            db->exec("DETACH DATABASE external;");
        }
        catch (const SQLite::Exception &e)
        {
            LOG_DEBUG("Failed to detach the database: {} {}:{}\n", e.what(), __FUNCTION__, __LINE__);
        }
    }

    return result;
}

void CorpusAccessPoint::preloadCache()
{
    RECORD_CALL();
    LOG_DEBUG("Preloading the corpus\n");
    if (!db)
    {
        LOG_DEBUG("Database is not initialized\n");
        return;
    }
    try
    {
        std::vector<std::string> tables;
        SQLite::Statement queryList(*db, "SELECT name FROM sqlite_master WHERE type='table'");
        while (queryList.executeStep())
        {
            std::string tableName = queryList.getColumn(0).getText();
            if (tableName == "sqlite_sequence")
            {
                continue;
            }
            tables.push_back(tableName);
        }
        for (const auto &t : tables)
        {
            db->exec(std::format("SELECT * FROM {};", t));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to preload table: {} {}:{}\n", e.what(), __FUNCTION__, __LINE__);
    }
}

void CorpusAccessPoint::dropTable(const char *name)
{
    RECORD_CALL();
    LOG_DEBUG("Deleting content of the table {0}\n", name);

    if (!db)
    {
        LOG_DEBUG("Database is not initialized\n");
        return;
    }

    try
    {
        db->exec(std::format("PRAGMA writable_schema = 1;"
                             "DELETE FROM '{0}';"
                             "DELETE FROM sqlite_sequence WHERE name = '{0}';"
                             "PRAGMA writable_schema = 0;",
                             name));
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
}

void CorpusAccessPoint::dropIndex()
{
    RECORD_CALL();
    LOG_DEBUG("Removing all indexes in the database\n");
    if (!db)
    {
        LOG_DEBUG("Database is not initialized\n");
        return;
    }
    std::vector<std::string> idxs;
    try
    {
        SQLite::Statement indexNames(*db, "SELECT name FROM sqlite_master WHERE type = 'index';");
        while (indexNames.executeStep())
        {
            std::string res = indexNames.getColumn(0);
            LOG_DEBUG("Found index {}\n", res);
            idxs.push_back(res);
        }

        for (const auto &i : idxs)
        {
            LOG_DEBUG("Dropping index {}\n", i);
            db->exec(std::format("DROP INDEX `{}`;", i));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
}

bool CorpusAccessPoint::isEmpty() const
{
    RECORD_CALL();
    static bool isFirstRun = true;
    if (!db)
    {
        LOG_DEBUG("Database is not initialized\n");
        return true;
    }

    if (!isFirstRun)
    {
        return isDBempty_;
    }

    try
    {
        const int64_t count = db->execAndGet("SELECT COUNT(*) FROM 'GLOSS';").getInt64();
        isDBempty_ = count > 0 ? false : true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Corpus Base", e);
        isDBempty_ = true;
    }
    isFirstRun = false;
    return isDBempty_;
}

/** Execute SQL, silently ignoring SQLite exceptions.
 *  When logCtx is non-null, logs the skipped statement. */
static bool trySqlExec(SQLite::Database &db, const char *sql, const char *logCtx = nullptr)
{
    try
    {
        db.exec(sql);
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        if (logCtx)
        {
            LOG_DEBUG("{}: skipped ({}): {}\n", logCtx, e.what(), sql);
        }
        return false;
    }
}

void CorpusAccessPoint::ensureIndexes()
{
    if (!db)
    {
        return;
    }

    // Each SQL is idempotent thanks to IF NOT EXISTS.
    // This is the shared catalogue for opens, imports and reindexing.
    // Keep BINARY access for exact lookups; separate NOCASE access serves
    // LIKE prefixes without replacing the equality indexes.
    static constexpr auto kIndexDDL = std::to_array<const char *>({
        // ── JMdict ──────────────────────────────────────────────────────
        "CREATE INDEX IF NOT EXISTS idx_gloss_lang_gloss ON GLOSS(g_lang, gloss);",
        "CREATE INDEX IF NOT EXISTS idx_gloss_lang_gloss_like ON GLOSS(g_lang, gloss COLLATE NOCASE);",
        // (entry_id, ID): gloss_by_id orders by ID to get sense order, and
        // covering it removes the temp B-tree sort. See PERF-ANALYSIS.md.
        "CREATE INDEX IF NOT EXISTS idx_gloss_entry ON GLOSS(entry_id, ID);",
        "CREATE INDEX IF NOT EXISTS idx_readelement_entryid ON ReadElement(entry_id);",
        "CREATE INDEX IF NOT EXISTS idx_readelement_reb ON ReadElement(reb);",
        "CREATE INDEX IF NOT EXISTS idx_kanjielement_entryid ON KanjiElement(entry_id);",
        "CREATE INDEX IF NOT EXISTS idx_kanjielement_keb ON KanjiElement(keb);",
        "CREATE INDEX IF NOT EXISTS idx_sense_entry ON SenseElement(entry_id);",
        "CREATE INDEX IF NOT EXISTS idx_sense_field ON SenseElement(field);",
        "CREATE INDEX IF NOT EXISTS idx_sense_dial ON SenseElement(dial);",
        "CREATE INDEX IF NOT EXISTS idx_pos_entry ON POS(entry_id);",
        "CREATE INDEX IF NOT EXISTS idx_pos_pos ON POS(pos);",
        "CREATE INDEX IF NOT EXISTS idx_misc_entry ON MISC(entry_id);",
        // ── KanjiDict ──────────────────────────────────────────────────
        "CREATE INDEX IF NOT EXISTS idx_kanjidict_literal ON KanjiDict(literal);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidict_cp_value ON KanjiDict(cp_value);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidict_jlpt ON KanjiDict(jlpt);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidict_strokes ON KanjiDict(stroke_count);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidict_grade ON KanjiDict(grade);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidict_freq ON KanjiDict(freq);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidictmeaning_kanjiId ON KanjiDictMeaning(kanjiID);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidictnanori_kanjiId ON KanjiDictNanori(kanjiID);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidicton_kanjiId ON KanjiDictOn(kanjiID);",
        "CREATE INDEX IF NOT EXISTS idx_kanjidictkun_kanjiId ON KanjiDictKun(kanjiID);",
        // ── Tatoeba ────────────────────────────────────────────────────
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_plain ON TatoebaIndices(plain_form);",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_reading ON TatoebaIndices(reading);",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_as_written ON TatoebaIndices(as_written);",
        // A sentence's words, for ranking examples by what the learner knows
        // (spec 032 T057, spec 012 A002): TatoebaIndices is the stored split.
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_tatoebaid ON TatoebaIndices(TatoebaID);",
        // NOTE: sense and good_example are deliberately NOT indexed — see
        // kRetiredIndexes below.
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnenglinks_jpnid ON TatoebaJPNENGLinks(JPNID);",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnenglinks_engid ON TatoebaJPNENGLinks(ENGID);",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnenglinks_engid_numeric ON "
        "TatoebaJPNENGLinks(CAST(ENGID AS NUMERIC));",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnruslinks_jpnid ON TatoebaJPNRUSLinks(JPNID);",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnruslinks_rusid ON TatoebaJPNRUSLinks(RUSID);",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_transcriptions_id ON TatoebaTranscriptions(TatoebaID);",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_audio_audioid ON TatoebaAudio(AudioID);",
        // The sentence bodies are fetched by ID for every example shown, and
        // both tables were unindexed: "WHERE id=?" was a full scan of 248k
        // rows for the Japanese side and 2.03M for the English, so a word
        // card with five examples read on the order of ten million rows and
        // took about a second per entry. That serialised behind the snippet
        // worker, delaying the *next* hover by up to half a minute (#336).
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnexamples_id ON TatoebaJPNExamples(ID);",
        "CREATE INDEX IF NOT EXISTS idx_tatoeba_engexamples_id ON TatoebaENGExamples(ID);",
        // ── KanjiVG ────────────────────────────────────────────────────
        // These tables had NO indexes at all on self-compiled corpora:
        // svg_by_cp scanned 38 MB of base64 per lookup (29 ms), and the
        // jukugo harvest does a hundred such lookups per round — measured
        // as the round start timing out the UI suite. The game corpus
        // ships these from the cutter; the full corpus heals them here.
        "CREATE INDEX IF NOT EXISTS idx_kanjivg_kvg ON KanjiVG(KVG);",
        "CREATE INDEX IF NOT EXISTS idx_kanjivg_group_groupId ON KanjiVG_group(groupID);",
        "CREATE INDEX IF NOT EXISTS idx_kanjivg_stroke_strokeId ON KanjiVG_stroke(strokeID);",
        "CREATE INDEX IF NOT EXISTS idx_kanjivg_stroke_group_strokeId ON KanjiVG_stroke_group(strokeID);",
        // ── UniDic ─────────────────────────────────────────────────────
        "CREATE INDEX IF NOT EXISTS idx_unidic_surface ON UniDic(surface);",
        "CREATE INDEX IF NOT EXISTS idx_unidic_lemma ON UniDic(lemma);",
        "CREATE INDEX IF NOT EXISTS idx_unidic_surface_form ON UniDic(surface_form);",
        // UniDic.ID is a plain INT, not the rowid: get_entry's "WHERE ID = ?"
        // scanned all 879k rows, 30 ms warm and 220 ms cold, once per row of
        // the hovered word, inside the card's draw (2026-10-06).
        "CREATE INDEX IF NOT EXISTS idx_unidic_id ON UniDic(ID);",
        // ── JLPT ───────────────────────────────────────────────────────
        // JLPT.ID is a plain INT, so it is NOT the rowid and needs a real
        // index. get_word_by_id scanned all 8,135 rows per call, 124,066
        // times in one profiled run - 28% of it. See PERF-ANALYSIS.md.
        "CREATE INDEX IF NOT EXISTS idx_jlpt_id ON JLPT(ID);",
        "CREATE INDEX IF NOT EXISTS idx_jlpt_level ON JLPT(level);",
        "CREATE INDEX IF NOT EXISTS idx_jlpt_word ON JLPT(word);",
        // ── ConjugatedForms (spec 032 T052) ─────────────────────────────
        // The card reads an entry's rows; a form finds its entry.
        "CREATE INDEX IF NOT EXISTS idx_conjugated_entry ON ConjugatedForms(entry_id);",
        "CREATE INDEX IF NOT EXISTS idx_conjugated_form ON ConjugatedForms(form);",
        "CREATE INDEX IF NOT EXISTS idx_wordnet_wordlemma ON WordNetSynonyms(wordLemma);",
    });

    // One-time migration: drop indexes that were previously created with
    // COLLATE NOCASE so the IF NOT EXISTS below recreates them with the
    // correct (BINARY) collation.  Gated on user_version so the heavy
    // re-index only happens once per database.
    static constexpr int32_t kSchemaVersion = 2;

    /// user_version at or above this means the corpus was built to a
    /// deliberate shape - a trimmed one - and must be left alone. Healing
    /// is for corpora this application compiled itself; a curated one ships
    /// exactly the indexes its consumer needs, and "helpfully" adding the
    /// rest undoes the trimming it exists for. A trimmed corpus grew 13.6 MB
    /// on first open - the English-gloss search index, rebuilt for a search
    /// its consumer never performs (#370).
    static constexpr int32_t kCuratedCorpus = 1000;
    static constexpr std::array<const char *, 16> kMigrationDrops = {
        "DROP INDEX IF EXISTS idx_gloss_lang_gloss;",
        "DROP INDEX IF EXISTS idx_readelement_reb;",
        "DROP INDEX IF EXISTS idx_kanjielement_keb;",
        "DROP INDEX IF EXISTS idx_sense_field;",
        "DROP INDEX IF EXISTS idx_sense_dial;",
        "DROP INDEX IF EXISTS idx_pos_pos;",
        "DROP INDEX IF EXISTS idx_kanjidict_literal;",
        "DROP INDEX IF EXISTS idx_kanjidict_cp_value;",
        "DROP INDEX IF EXISTS idx_tatoeba_indices_plain;",
        "DROP INDEX IF EXISTS idx_tatoeba_indices_reading;",
        "DROP INDEX IF EXISTS idx_tatoeba_indices_as_written;",
        "DROP INDEX IF EXISTS idx_tatoeba_indices_sense;",
        "DROP INDEX IF EXISTS idx_unidic_surface;",
        "DROP INDEX IF EXISTS idx_unidic_lemma;",
        "DROP INDEX IF EXISTS idx_unidic_surface_form;",
        "DROP INDEX IF EXISTS idx_jlpt_word;",
    };

    // v2: indexes that were built for every user and never queried. Nothing
    // in the codebase filters TatoebaIndices by sense (25 distinct values) or
    // by good_example (a flag: 1.15M zeros to 32k ones) — an index over 1.17M
    // rows that no WHERE clause can use. Retiring both returns ~21 MB per
    // install, and the query planner never wanted them anyway.
    static constexpr std::array<const char *, 2> kRetiredIndexes = {
        "DROP INDEX IF EXISTS idx_tatoeba_indices_sense;",
        "DROP INDEX IF EXISTS idx_tatoeba_indices_good_example;",
    };

    try
    {
        const int32_t ver = db->execAndGet("PRAGMA user_version;").getInt();
        if (ver >= kCuratedCorpus)
        {
            LOG_DEBUG("ensureIndexes: curated corpus (v{}), leaving its schema untouched\n", ver);
            return;
        }
        const auto schemaBefore = db->execAndGet("PRAGMA main.schema_version;").getInt();
        if (ver < kSchemaVersion)
        {
            LOG_DEBUG("ensureIndexes: migrating schema v{} → v{}\n", ver, kSchemaVersion);
            // Staged: a database already at v1 needs only the v2 step.
            if (ver < 1)
            {
                for (const auto &drop : kMigrationDrops)
                {
                    trySqlExec(*db, drop);
                }
            }
            if (ver < 2)
            {
                for (const auto &drop : kRetiredIndexes)
                {
                    trySqlExec(*db, drop);
                }
            }
            db->exec(std::format("PRAGMA user_version = {};", kSchemaVersion));
        }

        static constexpr std::array<std::pair<std::string_view, std::string_view>, 4> kIdIndexes = {{
            {"idx_tatoeba_jpnexamples_id", "TatoebaJPNExamples"},
            {"idx_tatoeba_engexamples_id", "TatoebaENGExamples"},
            {"idx_unidic_id", "UniDic"},
            {"idx_jlpt_id", "JLPT"},
        }};
        SQLite::Statement present(*db, "SELECT EXISTS(SELECT 1 FROM sqlite_master WHERE type='index' AND name=?);");
        bool created = false;
        for (const auto &ddl : kIndexDDL)
        {
            // An index new to this corpus is built once, on this open; say
            // what it cost, since the learner waited for it.
            const std::string_view text(ddl);
            const std::size_t nameStart = text.find("EXISTS ") + 7;
            const std::string name(text.substr(nameStart, text.find(' ', nameStart) - nameStart));
            present.reset();
            present.bind(1, name);
            const bool existed = present.executeStep() && present.getColumn(0).getInt() != 0;
            present.reset();
            bool nativeKey = false;
            for (const auto &[index, table] : kIdIndexes)
            {
                if (name == index && hasRowidIdKey(*db, std::string(table)))
                {
                    nativeKey = true;
                    // Only the exact owned compensating index is retired.
                    // A custom covering/unique/partial index keeps its meaning.
                    if (existed && isOwnedIdIndex(*db, std::string(table), name))
                    {
                        db->exec("DROP INDEX main." + quoteIdentifier(name) + ";");
                    }
                    break;
                }
            }
            if (nativeKey)
            {
                continue;
            }
            const auto started = std::chrono::steady_clock::now();
            if (trySqlExec(*db, ddl, "ensureIndexes") && !existed)
            {
                created = true;
                LOG_INFO(
                    "ensureIndexes: created {} in {} ms\n", name,
                    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started)
                        .count());
            }
        }

        // Refresh query-planner statistics so index selectivity is known.
        // Without this, the optimizer may pick low-selectivity indexes
        // (e.g. g_lang on GLOSS) instead of entry_id. Only when an index was
        // created here or the corpus carries no statistics: ANALYZE over the
        // whole corpus was most of the 1.8 s every open paid (spec 038,
        // research R4), and a corpus's statistics change only with its data.
        SQLite::Statement stats(*db, "SELECT EXISTS(SELECT 1 FROM sqlite_master WHERE name='sqlite_stat1');");
        const bool haveStats = stats.executeStep() && stats.getColumn(0).getInt() != 0;

        // Release sqlite_master readers before a stale catalogue is dropped.
        present.reset();
        stats.reset();
        for (const bool reading : {true, false})
        {
            try
            {
                ensureTatoebaWordIndex(*db, reading);
            }
            catch (const SQLite::Exception &e)
            {
                LOG_DEBUG("ensureIndexes: word catalogue unavailable: {}\n", e.what());
            }
        }
        // Optional derived lookup; failure leaves substring scans available.
        try
        {
            ensureTatoebaExactSentenceIndex(*db);
        }
        catch (const SQLite::Exception &e)
        {
            LOG_DEBUG("ensureIndexes: exact Tatoeba lookup unavailable: {}\n", e.what());
        }
        try
        {
            ensureTatoebaWrittenForms(*db);
        }
        catch (const SQLite::Exception &e)
        {
            LOG_DEBUG("ensureIndexes: TatoebaWrittenForms unavailable: {}\n", e.what());
        }

        for (const bool english : {false, true})
        {
            try
            {
                ensureTatoebaSentenceIndex(*db, english);
            }
            catch (const SQLite::Exception &e)
            {
                LOG_DEBUG("ensureIndexes: sentence substring index unavailable: {}\n", e.what());
            }
        }

        const auto schemaAfter = db->execAndGet("PRAGMA main.schema_version;").getInt();
        if (created || !haveStats || schemaBefore != schemaAfter)
        {
            // SQLite 3.46+ bounds analysis automatically. Include all tables
            // here because a just-opened import connection has no query history.
            trySqlExec(*db, sqlite3_libversion_number() >= 3046000 ? "PRAGMA optimize=0x10002;" : "ANALYZE;");
        }
        LOG_DEBUG("ensureIndexes: done, all DDL processed\n");
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("ensureIndexes failed: {} {}:{}\n", e.what(), __FUNCTION__, __LINE__);
    }
}
} // namespace Nihongo
