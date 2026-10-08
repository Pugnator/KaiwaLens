#include "user_notes.hh"
#include <cstdint>
#include <format>
#include <filesystem>
#include <fstream>
#include "settings/manager.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <SQLiteCpp/SQLiteCpp.h>

namespace Notes
{
const std::string SQL_SCHEME =
    "CREATE TABLE IF NOT EXISTS WordList (ID INTEGER PRIMARY KEY AUTOINCREMENT, jmid TEXT UNIQUE, USERID INTEGER);"
    "CREATE TABLE IF NOT EXISTS KanjiList (ID INTEGER PRIMARY KEY AUTOINCREMENT, kanjiid TEXT UNIQUE, USERID INTEGER);"
    "CREATE TABLE IF NOT EXISTS ExampleList (ID INTEGER PRIMARY KEY AUTOINCREMENT, tatoebaid TEXT UNIQUE, USERID "
    "INTEGER);";

const std::string SQL_OPTIONS = "PRAGMA main.page_size = 4096;"
                                "PRAGMA main.cache_size=10000;"
                                "PRAGMA main.synchronous=OFF;"
                                "PRAGMA foreign_keys = ON;"
                                "PRAGMA main.journal_mode=WAL;"
                                "PRAGMA wal_autocheckpoint=1000;"
                                "PRAGMA main.temp_store=MEMORY;";

UserNotes::UserNotes()
{
    RECORD_CALL();
    try
    {
        db = std::make_shared<SQLite::Database>(Settings::getUserDatabasePath(),
                                                SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        // The lookup log writes to this database from its own connection,
        // and another process can have it open. Without a timeout a write
        // that meets their lock failed at once with SQLITE_BUSY: a note not
        // saved - the likely cause of lua_usernotes failing once under the
        // release's parallel ctest (2026-10-08) and passing on every rerun.
        db->setBusyTimeout(2000);
        db->exec(SQL_OPTIONS);
        db->exec(SQL_SCHEME);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Corpus startup exception: {}\r\n", e.what());
    }
}

bool UserNotes::addWord(const uint32_t id, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "INSERT INTO WordList(jmid, USERID) VALUES(?, ?);");
        sqlStmt.bind(1, id);
        sqlStmt.bind(2, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to add word {}: {}\r\n", id, e.what());
        return false;
    }
    return true;
}

bool UserNotes::rmWord(const uint32_t id, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "DELETE FROM WordList WHERE jmid=? AND USERID=?;");
        sqlStmt.bind(1, id);
        sqlStmt.bind(2, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the word {}: {}\r\n", id, e.what());
        return false;
    }
    return true;
}

std::vector<uint32_t> UserNotes::getUserWordNotesList(int64_t userId) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement sqlStmt(*db, "SELECT jmid FROM WordList WHERE USERID=?;");
        sqlStmt.bind(1, userId);
        while (sqlStmt.executeStep())
        {
            uint32_t id = sqlStmt.getColumn(0).getUInt();
            result.emplace_back(id);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to get word list: {0}\r\n", e.what());
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> UserNotes::getUserKanjiNotesList(int64_t userId) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement sqlStmt(*db, "SELECT kanjiid FROM KanjiList WHERE USERID=?;");
        sqlStmt.bind(1, userId);
        while (sqlStmt.executeStep())
        {
            uint32_t id = sqlStmt.getColumn(0).getUInt();
            result.emplace_back(id);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to get kanji list: {0}\r\n", e.what());
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> UserNotes::getUserSentenceNotesList(int64_t userId) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement sqlStmt(*db, "SELECT tatoebaid FROM ExampleList WHERE USERID=?;");
        sqlStmt.bind(1, userId);
        while (sqlStmt.executeStep())
        {
            uint32_t id = sqlStmt.getColumn(0).getUInt();
            result.emplace_back(id);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to get sentence list: {0}\r\n", e.what());
        return std::vector<uint32_t>();
    }
    return result;
}

bool UserNotes::addKanji(const uint32_t kanjiId, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "INSERT INTO KanjiList(kanjiid, USERID) VALUES(?, ?);");
        sqlStmt.bind(1, kanjiId);
        sqlStmt.bind(2, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to add kanji {}: {}\r\n", kanjiId, e.what());
        return false;
    }
    return true;
}

bool UserNotes::rmKanji(const uint32_t kanjiId, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "DELETE FROM KanjiList WHERE kanjiid=? AND USERID=?;");
        sqlStmt.bind(1, kanjiId);
        sqlStmt.bind(2, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the word {}: {}\r\n", kanjiId, e.what());
        return false;
    }
    return true;
}

bool UserNotes::addSentence(const uint32_t tatoebaId, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "INSERT INTO ExampleList(tatoebaid, USERID) VALUES(?, ?);");
        sqlStmt.bind(1, tatoebaId);
        sqlStmt.bind(2, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to add sentence {}: {}\r\n", tatoebaId, e.what());
        return false;
    }
    return true;
}

bool UserNotes::rmSentence(const uint32_t tatoebaId, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "DELETE FROM ExampleList WHERE tatoebaid=? AND USERID=?;");
        sqlStmt.bind(1, tatoebaId);
        sqlStmt.bind(2, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the word {}: {}\r\n", tatoebaId, e.what());
        return false;
    }
    return true;
}

bool UserNotes::isWordAdded(const uint32_t id, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "SELECT COUNT (jmid) FROM WordList WHERE jmid=? AND USERID=?;");
        sqlStmt.bind(1, id);
        sqlStmt.bind(2, userId);
        if (sqlStmt.executeStep())
        {
            const int64_t result = sqlStmt.getColumn(0).getInt64();
            return result ? true : false;
        }
        return false;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the word {}: {}\r\n", id, e.what());
        return false;
    }
}

bool UserNotes::isKanjiAdded(const uint32_t kanjiId, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement kanjiList(*db, "SELECT COUNT (kanjiid) FROM KanjiList WHERE kanjiid=? AND USERID=?;");
        kanjiList.bind(1, kanjiId);
        kanjiList.bind(2, userId);
        if (kanjiList.executeStep())
        {
            const int64_t result = kanjiList.getColumn(0).getInt64();
            return result ? true : false;
        }
        return false;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the word {}: {}\r\n", kanjiId, e.what());
        return false;
    }
}

bool UserNotes::isSentenceAdded(const uint32_t tatoebaId, int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "SELECT COUNT (tatoebaid) FROM ExampleList WHERE tatoebaid=? AND USERID=?;");
        sqlStmt.bind(1, tatoebaId);
        sqlStmt.bind(2, userId);
        if (sqlStmt.executeStep())
        {
            const int64_t result = sqlStmt.getColumn(0).getInt64();
            return result ? true : false;
        }
        return false;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the sentence {}: {}\r\n", tatoebaId, e.what());
        return false;
    }
}

void UserNotes::wordNotesListClear(int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "DELETE FROM WordList WHERE USERID=?;");
        sqlStmt.bind(1, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the word notes: {}\r\n", e.what());
    }
}

void UserNotes::kanjiNotesListClear(int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "DELETE FROM KanjiList WHERE USERID=?;");
        sqlStmt.bind(1, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the kanji notes: {}\r\n", e.what());
    }
}

void UserNotes::sentenceNotesListClear(int64_t userId) const
{
    RECORD_CALL();
    try
    {
        SQLite::Statement sqlStmt(*db, "DELETE FROM ExampleList WHERE USERID=?;");
        sqlStmt.bind(1, userId);
        sqlStmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to remove the sentence notes: {}\r\n", e.what());
    }
}

bool UserNotes::exportWordList(int64_t userId, const std::string &filename) const
{
    RECORD_CALL();
    try
    {
        std::ofstream csvFile(filename);
        if (!csvFile.is_open())
        {
            LOG_INFO("Failed to open file {}\r\n", filename);
            return false;
        }

        SQLite::Statement query(*db, "SELECT * FROM WordList WHERE USERID=?;");
        query.bind(1, userId);
        while (query.executeStep())
        {
            int32_t id = query.getColumn("ID");
            csvFile << id << ","
                    << "\n";
        }

        csvFile.close();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to export Word notes: {}\r\n", e.what());
        return false;
    }
    return true;
}

bool UserNotes::exportKanjiList(int64_t userId, const std::string &filename) const
{
    RECORD_CALL();
    try
    {
        std::ofstream csvFile(filename);
        if (!csvFile.is_open())
        {
            LOG_INFO("Failed to open file {}\r\n", filename);
            return false;
        }

        SQLite::Statement query(*db, "SELECT ID FROM KanjiList WHERE USERID=?;");
        query.bind(1, userId);
        while (query.executeStep())
        {
            int32_t id = query.getColumn("ID");
            csvFile << id << ","
                    << "\n";
        }

        csvFile.close();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to export Kanji notes: {}\r\n", e.what());
        return false;
    }
    return true;
}

bool UserNotes::exportSentenceList(int64_t userId, const std::string &filename) const
{
    RECORD_CALL();
    try
    {
        std::ofstream csvFile(filename);
        if (!csvFile.is_open())
        {
            LOG_INFO("Failed to open file {}\r\n", filename);
            return false;
        }

        SQLite::Statement query(*db, "SELECT ID FROM ExampleList WHERE USERID=?;");
        query.bind(1, userId);
        while (query.executeStep())
        {
            int32_t id = query.getColumn("ID");
            csvFile << id << ","
                    << "\n";
        }

        csvFile.close();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("Failed to export Sentence notes: {}\r\n", e.what());
        return false;
    }
    return true;
}

bool UserNotes::importWordList(int64_t userId, const std::string &filename) const
{
    RECORD_CALL();
    try
    {
        std::ifstream csvFile(filename);
        if (!csvFile.is_open())
        {
            LOG_DEBUG("Failed to open file {}\r\n", filename);
            return false;
        }

        std::string line;
        while (std::getline(csvFile, line))
        {
            int32_t id = std::stoi(line);
            SQLite::Statement query(*db, "INSERT INTO WordList(jmid, USERID) VALUES(?, ?);");
            query.bind(1, id);
            query.bind(2, userId);
            query.exec();
        }

        csvFile.close();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Notes import", e);
        return false;
    }
    return true;
}

bool UserNotes::importKanjiList(int64_t userId, const std::string &filename) const
{
    RECORD_CALL();
    try
    {
        std::ifstream csvFile(filename);
        if (!csvFile.is_open())
        {
            LOG_DEBUG("Failed to open file {}\r\n", filename);
            return false;
        }

        std::string line;
        while (std::getline(csvFile, line))
        {
            int32_t id = std::stoi(line);
            SQLite::Statement query(*db, "INSERT INTO KanjiList(kanjiid, USERID) VALUES(?, ?);");
            query.bind(1, id);
            query.bind(2, userId);
            query.exec();
        }

        csvFile.close();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Notes import", e);
        return false;
    }
    return true;
}

bool UserNotes::importSentenceList(int64_t userId, const std::string &filename) const
{
    RECORD_CALL();
    try
    {
        std::ifstream csvFile(filename);
        if (!csvFile.is_open())
        {
            LOG_DEBUG("Failed to open file {}\r\n", filename);
            return false;
        }

        std::string line;
        while (std::getline(csvFile, line))
        {
            int32_t id = std::stoi(line);
            SQLite::Statement query(*db, "INSERT INTO ExampleList(tatoebaid, USERID) VALUES(?, ?);");
            query.bind(1, id);
            query.bind(2, userId);
            query.exec();
        }

        csvFile.close();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Notes import", e);
        return false;
    }
    return true;
}

bool notesAddWord(const uint32_t jmid, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->addWord(jmid, userId);
}

bool notesRmWord(const uint32_t jmid, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->rmWord(jmid, userId);
}

bool notesAddKanji(const uint32_t kanjiId, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->addKanji(kanjiId, userId);
}

bool notesRmKanji(const uint32_t kanjiId, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->rmKanji(kanjiId, userId);
}

bool notesAddSentence(const uint32_t tatoebaId, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->addSentence(tatoebaId, userId);
}

bool notesRmSentence(const uint32_t tatoebaId, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->rmSentence(tatoebaId, userId);
}

bool notesIsWordAdded(const uint32_t jmid, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->isWordAdded(jmid, userId);
}

bool notesIsKanjiAdded(const uint32_t kanjiId, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->isKanjiAdded(kanjiId, userId);
}

bool notesIsSentenceAdded(const uint32_t tatoebaId, int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->isSentenceAdded(tatoebaId, userId);
}

void notesWordNotesListClear(int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    userNotes->wordNotesListClear(userId);
}

void notesKanjiNotesListClear(int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    userNotes->kanjiNotesListClear(userId);
}

void notesSentenceNotesListClear(int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    userNotes->sentenceNotesListClear(userId);
}

bool notesExportWordList(int64_t userId, const std::string &filename)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->exportWordList(userId, filename);
}

bool notesExportKanjiList(int64_t userId, const std::string &filename)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->exportKanjiList(userId, filename);
}

bool notesExportSentenceList(int64_t userId, const std::string &filename)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->exportSentenceList(userId, filename);
}

bool notesImportWordList(int64_t userId, const std::string &filename)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->importWordList(userId, filename);
}

bool notesImportKanjiList(int64_t userId, const std::string &filename)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->importKanjiList(userId, filename);
}

bool notesImportSentenceList(int64_t userId, const std::string &filename)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->importSentenceList(userId, filename);
}

std::vector<uint32_t> notesGetUserWordNotesList(int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->getUserWordNotesList(userId);
}

std::vector<uint32_t> notesGetUserKanjiNotesList(int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->getUserKanjiNotesList(userId);
}

std::vector<uint32_t> notesGetUserSentenceNotesList(int64_t userId)
{
    RECORD_CALL();
    auto userNotes = std::make_shared<UserNotes>();
    return userNotes->getUserSentenceNotesList(userId);
}
} // namespace Notes