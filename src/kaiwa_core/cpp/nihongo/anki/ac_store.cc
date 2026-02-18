/**
 * @file ac_store.cc
 * @brief SQLite repository implementation.
 */

#include "ac_store.hpp"
#include <stdexcept>

namespace Anki
{

    static constexpr int CURRENT_SCHEMA_VERSION = 2;

    AcStore::AcStore(const std::string &dbPath)
    {
        db_ = std::make_unique<SQLite::Database>(
            dbPath, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);

        // Pragmas
        db_->exec("PRAGMA journal_mode = WAL");
        db_->exec("PRAGMA synchronous = NORMAL");
        db_->exec("PRAGMA foreign_keys = ON");
        db_->exec("PRAGMA page_size = 4096");
        db_->exec("PRAGMA cache_size = 5000");
        db_->exec("PRAGMA temp_store = MEMORY");

        createSchema();
        runMigrations();
    }

    void AcStore::createSchema()
    {
        db_->exec(R"(
        CREATE TABLE IF NOT EXISTS sync_meta (
            key   TEXT PRIMARY KEY,
            value TEXT
        )
    )");

        db_->exec(R"(
        CREATE TABLE IF NOT EXISTS study_items (
            id              INTEGER PRIMARY KEY AUTOINCREMENT,
            anki_note_id    INTEGER NOT NULL UNIQUE,
            model_name      TEXT NOT NULL,
            deck_name       TEXT NOT NULL,
            surface         TEXT NOT NULL,
            reading         TEXT DEFAULT '',
            meaning         TEXT DEFAULT '',
            example_ja      TEXT DEFAULT '',
            example_en      TEXT DEFAULT '',
            parts_of_speech TEXT DEFAULT '',
            tags            TEXT DEFAULT '',
            jlpt_level      TEXT DEFAULT '',
            anki_card_ids   TEXT DEFAULT '[]',
            anki_mod        INTEGER DEFAULT 0,
            imported_at     TEXT DEFAULT (datetime('now')),
            updated_at      TEXT DEFAULT (datetime('now'))
        )
    )");

        db_->exec("CREATE UNIQUE INDEX IF NOT EXISTS idx_si_anki_note ON study_items(anki_note_id)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_si_deck ON study_items(deck_name)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_si_surface ON study_items(surface)");

        db_->exec(R"(
        CREATE TABLE IF NOT EXISTS exported_notes (
            id              INTEGER PRIMARY KEY AUTOINCREMENT,
            anki_note_id    INTEGER UNIQUE,
            deck_name       TEXT NOT NULL,
            model_name      TEXT NOT NULL,
            surface         TEXT NOT NULL,
            reading         TEXT DEFAULT '',
            meaning         TEXT DEFAULT '',
            tags            TEXT DEFAULT '',
            created_at      TEXT DEFAULT (datetime('now')),
            status          TEXT DEFAULT 'pending',
            error_message   TEXT DEFAULT ''
        )
    )");

        db_->exec("CREATE INDEX IF NOT EXISTS idx_en_surface_deck ON exported_notes(surface, deck_name)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_en_status ON exported_notes(status)");

        // Initialize schema version
        db_->exec("INSERT OR IGNORE INTO sync_meta(key, value) VALUES('schema_version', '1')");
    }

    void AcStore::runMigrations()
    {
        int version = getSchemaVersion();
        if (version >= CURRENT_SCHEMA_VERSION)
            return;

        // v1 → v2: Add last_synced column to study_items for conflict detection
        if (version < 2)
        {
            SQLite::Transaction tx(*db_);
            try
            {
                db_->exec("ALTER TABLE study_items ADD COLUMN last_synced TEXT DEFAULT ''");
            }
            catch (const SQLite::Exception &)
            {
                // Column may already exist if migration was partially applied
            }
            // Write directly to avoid mutex re-entry
            db_->exec("INSERT OR REPLACE INTO sync_meta(key, value) VALUES('schema_version', '2')");
            tx.commit();
        }

        // Future migrations:
        // if (version < 3) { migrate_v2_to_v3(); }
    }

    // ──────── Study Items ────────

    void AcStore::insertOrReplaceStudyItem(const StudyItemData &item)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        SQLite::Statement stmt(*db_, R"(
        INSERT OR REPLACE INTO study_items
            (anki_note_id, model_name, deck_name, surface, reading, meaning,
             example_ja, example_en, parts_of_speech, tags, jlpt_level,
             anki_card_ids, anki_mod, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, datetime('now'))
    )");

        stmt.bind(1, static_cast<int64_t>(item.ankiNoteId));
        stmt.bind(2, item.modelName);
        stmt.bind(3, item.deckName);
        stmt.bind(4, item.surface);
        stmt.bind(5, item.reading);
        stmt.bind(6, item.meaning);
        stmt.bind(7, item.exampleJa);
        stmt.bind(8, item.exampleEn);
        stmt.bind(9, item.partsOfSpeech);
        stmt.bind(10, item.tags);
        stmt.bind(11, item.jlptLevel);
        stmt.bind(12, item.ankiCardIds);
        stmt.bind(13, static_cast<int64_t>(item.ankiMod));

        stmt.exec();
    }

    std::vector<StudyItemData> AcStore::queryStudyItems(const std::string &deckFilter,
                                                        const std::string &tagFilter,
                                                        int limit)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        std::string sql = "SELECT id, anki_note_id, model_name, deck_name, surface, "
                          "reading, meaning, example_ja, example_en, parts_of_speech, "
                          "tags, jlpt_level, anki_card_ids, anki_mod FROM study_items";

        std::vector<std::string> conditions;
        if (!deckFilter.empty())
            conditions.push_back("deck_name = ?");
        if (!tagFilter.empty())
            conditions.push_back("tags LIKE '%' || ? || '%'");

        if (!conditions.empty())
        {
            sql += " WHERE ";
            for (size_t i = 0; i < conditions.size(); ++i)
            {
                if (i > 0)
                    sql += " AND ";
                sql += conditions[i];
            }
        }

        sql += " ORDER BY anki_note_id ASC";
        if (limit > 0)
            sql += " LIMIT " + std::to_string(limit);

        SQLite::Statement stmt(*db_, sql);
        int bindIdx = 1;
        if (!deckFilter.empty())
            stmt.bind(bindIdx++, deckFilter);
        if (!tagFilter.empty())
            stmt.bind(bindIdx++, tagFilter);

        std::vector<StudyItemData> results;
        while (stmt.executeStep())
        {
            StudyItemData item;
            item.id = stmt.getColumn(0).getInt64();
            item.ankiNoteId = stmt.getColumn(1).getInt64();
            item.modelName = stmt.getColumn(2).getString();
            item.deckName = stmt.getColumn(3).getString();
            item.surface = stmt.getColumn(4).getString();
            item.reading = stmt.getColumn(5).getString();
            item.meaning = stmt.getColumn(6).getString();
            item.exampleJa = stmt.getColumn(7).getString();
            item.exampleEn = stmt.getColumn(8).getString();
            item.partsOfSpeech = stmt.getColumn(9).getString();
            item.tags = stmt.getColumn(10).getString();
            item.jlptLevel = stmt.getColumn(11).getString();
            item.ankiCardIds = stmt.getColumn(12).getString();
            item.ankiMod = stmt.getColumn(13).getInt64();
            results.push_back(std::move(item));
        }

        return results;
    }

    int AcStore::getStudyItemCount(const std::string &deckFilter)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        std::string sql = "SELECT COUNT(*) FROM study_items";
        if (!deckFilter.empty())
            sql += " WHERE deck_name = ?";

        SQLite::Statement stmt(*db_, sql);
        if (!deckFilter.empty())
            stmt.bind(1, deckFilter);

        if (stmt.executeStep())
        {
            return stmt.getColumn(0).getInt();
        }
        return 0;
    }

    std::vector<std::string> AcStore::getDistinctDeckNames()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> names;
        SQLite::Statement stmt(*db_,
                               "SELECT DISTINCT deck_name FROM study_items ORDER BY deck_name");
        while (stmt.executeStep())
        {
            names.push_back(stmt.getColumn(0).getString());
        }
        return names;
    }

    std::optional<StudyItemData> AcStore::getStudyItemById(int64_t localId)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        SQLite::Statement stmt(*db_,
                               "SELECT id, anki_note_id, model_name, deck_name, surface, "
                               "reading, meaning, example_ja, example_en, parts_of_speech, "
                               "tags, jlpt_level, anki_card_ids, anki_mod FROM study_items WHERE id = ?");
        stmt.bind(1, static_cast<int64_t>(localId));

        if (stmt.executeStep())
        {
            StudyItemData item;
            item.id = stmt.getColumn(0).getInt64();
            item.ankiNoteId = stmt.getColumn(1).getInt64();
            item.modelName = stmt.getColumn(2).getString();
            item.deckName = stmt.getColumn(3).getString();
            item.surface = stmt.getColumn(4).getString();
            item.reading = stmt.getColumn(5).getString();
            item.meaning = stmt.getColumn(6).getString();
            item.exampleJa = stmt.getColumn(7).getString();
            item.exampleEn = stmt.getColumn(8).getString();
            item.partsOfSpeech = stmt.getColumn(9).getString();
            item.tags = stmt.getColumn(10).getString();
            item.jlptLevel = stmt.getColumn(11).getString();
            item.ankiCardIds = stmt.getColumn(12).getString();
            item.ankiMod = stmt.getColumn(13).getInt64();
            return item;
        }
        return std::nullopt;
    }

    // ──────── Exported Notes ────────

    int64_t AcStore::insertExportedNote(const ExportedNoteData &note)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        SQLite::Statement stmt(*db_, R"(
        INSERT INTO exported_notes
            (deck_name, model_name, surface, reading, meaning, tags, status)
        VALUES (?, ?, ?, ?, ?, ?, ?)
    )");

        stmt.bind(1, note.deckName);
        stmt.bind(2, note.modelName);
        stmt.bind(3, note.surface);
        stmt.bind(4, note.reading);
        stmt.bind(5, note.meaning);
        stmt.bind(6, note.tags);
        stmt.bind(7, note.status.empty() ? "pending" : note.status);

        stmt.exec();
        return db_->getLastInsertRowid();
    }

    void AcStore::updateExportedNoteStatus(int64_t rowId, const std::string &status,
                                           int64_t ankiNoteId,
                                           const std::string &errorMessage)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        if (ankiNoteId > 0)
        {
            SQLite::Statement stmt(*db_,
                                   "UPDATE exported_notes SET status = ?, anki_note_id = ?, error_message = ? WHERE id = ?");
            stmt.bind(1, status);
            stmt.bind(2, static_cast<int64_t>(ankiNoteId));
            stmt.bind(3, errorMessage);
            stmt.bind(4, static_cast<int64_t>(rowId));
            stmt.exec();
        }
        else
        {
            SQLite::Statement stmt(*db_,
                                   "UPDATE exported_notes SET status = ?, error_message = ? WHERE id = ?");
            stmt.bind(1, status);
            stmt.bind(2, errorMessage);
            stmt.bind(3, static_cast<int64_t>(rowId));
            stmt.exec();
        }
    }

    bool AcStore::findExportedNote(const std::string &surface, const std::string &deckName)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        SQLite::Statement stmt(*db_,
                               "SELECT id FROM exported_notes WHERE surface = ? AND deck_name = ? "
                               "AND status IN ('confirmed', 'pending', 'duplicate') LIMIT 1");
        stmt.bind(1, surface);
        stmt.bind(2, deckName);

        return stmt.executeStep();
    }

    // ──────── Sync Meta ────────

    std::string AcStore::readSyncMeta(const std::string &key)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        SQLite::Statement stmt(*db_, "SELECT value FROM sync_meta WHERE key = ?");
        stmt.bind(1, key);

        if (stmt.executeStep())
        {
            return stmt.getColumn(0).getString();
        }
        return "";
    }

    void AcStore::writeSyncMeta(const std::string &key, const std::string &value)
    {
        std::lock_guard<std::mutex> lock(mutex_);

        SQLite::Statement stmt(*db_,
                               "INSERT OR REPLACE INTO sync_meta(key, value) VALUES(?, ?)");
        stmt.bind(1, key);
        stmt.bind(2, value);
        stmt.exec();
    }

    int AcStore::getSchemaVersion()
    {
        std::string ver = readSyncMeta("schema_version");
        if (ver.empty())
            return 0;
        try
        {
            return std::stoi(ver);
        }
        catch (...)
        {
            return 0;
        }
    }

} // namespace Anki
