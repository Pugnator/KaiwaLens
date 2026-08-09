#pragma once

#include <SQLiteCpp/SQLiteCpp.h>

#include <array>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>

#include "logger/log.hpp"
#include <util/string_hash.hpp>

class SqlitePragmaTuner
{
  public:
    explicit SqlitePragmaTuner(SQLite::Database &db) : db_(db)
    {
        for (const auto &[pragma, _] : targetPragmas_)
        {
            originalValues_[pragma] = fetch(pragma);
        }

        for (const auto &[pragma, value] : targetPragmas_)
        {
            try
            {
                set(pragma, value);
            }
            catch (const SQLite::Exception &e)
            {
                LOG_DEBUG("Failed to set PRAGMA {}: {}\n", pragma, e.what());
            }
        }
    }

    ~SqlitePragmaTuner()
    {
        for (const auto &[pragma, value] : originalValues_)
        {
            if (value.empty())
            {
                continue;
            }

            try
            {
                set(pragma, value);
            }
            catch (const SQLite::Exception &e)
            {
                LOG_DEBUG("Failed to restore PRAGMA {}: {}\n", pragma, e.what());
            }
        }
    }

    SqlitePragmaTuner(const SqlitePragmaTuner &) = delete;
    SqlitePragmaTuner &operator=(const SqlitePragmaTuner &) = delete;
    SqlitePragmaTuner(SqlitePragmaTuner &&) = delete;
    SqlitePragmaTuner &operator=(SqlitePragmaTuner &&) = delete;

  private:
    SQLite::Database &db_;
    std::unordered_map<std::string, std::string, StringHash, std::equal_to<>> originalValues_;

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

    inline static constexpr std::array<std::pair<const char *, const char *>, 6> targetPragmas_ = {
        {{"journal_mode", "MEMORY"},
         {"synchronous", "OFF"},
         {"temp_store", "MEMORY"},
         {"locking_mode", "EXCLUSIVE"},
         {"cache_size", "-32768"},
         {"wal_autocheckpoint", "0"}}};
};
