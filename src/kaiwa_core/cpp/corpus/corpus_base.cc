#include <random>
#include <chrono>
#include <thread>
#include "corpus_base.hpp"
#include "dict_mgmt.hpp"
#include "settings/manager.hpp"
#include "base_dict_compiler.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include <SQLiteCpp/Backup.h>
#include "../sqlite3/sqlite3.h"
#include <filesystem>
#include <format>

namespace Nihongo
{
  constexpr size_t DATABASE_BUSY_TIMEOUT = 10000;

  CorpusAccessPoint::CorpusAccessPoint(const std::string &dictFile)
  {
    RECORD_CALL();
    try
    {
      LOG_DEBUG("Creating the database '{}'\n", dictFile.empty()? Settings::getMainDatabasePath() : dictFile);
      db = std::make_shared<SQLite::Database>(
          dictFile.empty()? Settings::getMainDatabasePath() : dictFile,
          SQLite::OPEN_READWRITE |
              SQLite::OPEN_CREATE |
              SQLite::OPEN_FULLMUTEX,
          DATABASE_BUSY_TIMEOUT);
      db->exec(SQL_OPTIONS);

      std::string query = SQLBuilder::CreateTableQuery(TableName::GlobalEvents);
      db->exec(query);
      
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("SQLite exception: {} at {} {}:{}\n", e.what(), __PRETTY_FUNCTION__, __FILE__, __LINE__);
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

        std::string dropQuery = "DROP TABLE " + tableName + ";";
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
    bool result = true;
    try
    {
      SQLite::Database external(dictFile, SQLite::OPEN_READONLY);
      std::string attachQuery = "ATTACH DATABASE ? AS external;";
      SQLite::Statement attachStmt(*db, attachQuery);
      attachStmt.bind(1, dictFile);
      attachStmt.exec();

      SQLite::Statement queryList(external, "SELECT name FROM sqlite_master WHERE type='table'");
      while (queryList.executeStep())
      {
        std::string tableName = queryList.getColumn(0).getText();
        if (tableName == "sqlite_sequence")
        {
          continue;
        }

        LOG_DEBUG("Merging table {}...\n", tableName);

        std::string dropTableQuery = "DROP TABLE IF EXISTS main." + tableName + ";";
        db->exec(dropTableQuery);

        std::string createTableQuery = "CREATE TABLE main." + tableName + " AS SELECT * FROM external." + tableName + ";";
        db->exec(createTableQuery);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to merge database {}: {} {}:{}\n", dictFile, e.what(), __FUNCTION__, __LINE__);
      result = false;
    }
    // Detach the external database
    std::string detachQuery = "DETACH DATABASE external;";
    try
    {
      db->exec(detachQuery);
    }
    catch(const SQLite::Exception& e)
    {
      LOG_DEBUG("Failed to detach the database: {} {}:{}\n", e.what(), __FUNCTION__, __LINE__);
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
      db->exec(std::format(
          "PRAGMA writable_schema = 1;"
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

  bool CorpusAccessPoint::isEmpty()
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
      std::string result = db->execAndGet("SELECT COUNT(*) FROM 'GLOSS';");
      uint32_t count = std::stoi(result);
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
}