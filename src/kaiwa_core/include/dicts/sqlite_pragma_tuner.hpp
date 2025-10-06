#pragma once

#include <SQLiteCpp/SQLiteCpp.h>

#include <string>
#include <unordered_map>
#include <utility>

#include "logger/log.hpp"

class SqlitePragmaTuner
{
public:
  explicit SqlitePragmaTuner(SQLite::Database &db) : db_(db)
  {
    for (const auto &entry : targetPragmas_)
    {
      originalValues_[entry.first] = fetch(entry.first);
    }

    for (const auto &entry : targetPragmas_)
    {
      try
      {
        set(entry.first, entry.second);
      }
      catch (const SQLite::Exception &e)
      {
        LOG_DEBUG("Failed to set PRAGMA {}: {}\n", entry.first, e.what());
      }
    }
  }

  ~SqlitePragmaTuner()
  {
    for (const auto &entry : originalValues_)
    {
      if (entry.second.empty())
      {
        continue;
      }

      try
      {
        set(entry.first, entry.second);
      }
      catch (const SQLite::Exception &e)
      {
        LOG_DEBUG("Failed to restore PRAGMA {}: {}\n", entry.first, e.what());
      }
    }
  }

  SqlitePragmaTuner(const SqlitePragmaTuner &) = delete;
  SqlitePragmaTuner &operator=(const SqlitePragmaTuner &) = delete;
  SqlitePragmaTuner(SqlitePragmaTuner &&) = delete;
  SqlitePragmaTuner &operator=(SqlitePragmaTuner &&) = delete;

private:
  SQLite::Database &db_;
  std::unordered_map<std::string, std::string> originalValues_;

  static std::string fetch(SQLite::Database &db, const std::string &name)
  {
    try
    {
      SQLite::Statement stmt(db, "PRAGMA " + name);
      if (stmt.executeStep())
      {
        const auto &column = stmt.getColumn(0);
        if (column.isNull())
        {
          return std::string();
        }
        const char *text = column.getText();
        return text ? std::string(text) : std::string();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to read PRAGMA {}: {}\n", name, e.what());
    }
    return std::string();
  }

  std::string fetch(const std::string &name)
  {
    return fetch(db_, name);
  }

  void set(const std::string &name, const std::string &value)
  {
    db_.exec("PRAGMA " + name + "=" + value);
  }

  inline static constexpr std::pair<const char *, const char *> targetPragmas_[] = {
      {"journal_mode", "MEMORY"},
      {"synchronous", "OFF"},
      {"temp_store", "MEMORY"},
      {"locking_mode", "EXCLUSIVE"},
      {"cache_size", "-32768"},
      {"wal_autocheckpoint", "0"}};
};
