#pragma once
#include "error.hpp"
#include <string>
#include <memory>
#include <vector>
#include <initializer_list>
#include <mutex>
#include "kaiwa_api.hpp"
namespace SQLite
{
class Database;
}

namespace Nihongo
{
inline constexpr const char *const SQL_OPTIONS = "PRAGMA main.page_size=8192;"
                                                 "PRAGMA main.cache_size=-307200;"
                                                 "PRAGMA main.synchronous=NORMAL;"
                                                 "PRAGMA foreign_keys=OFF;"
                                                 "PRAGMA main.journal_mode=WAL;"
                                                 "PRAGMA main.temp_store=MEMORY;"
                                                 "PRAGMA main.mmap_size=268435456;";

inline constexpr const char *const SQL_DROP_ALL =
    "PRAGMA writable_schema = 1;"
    "DELETE FROM sqlite_master WHERE TYPE IN ('table', 'index', 'trigger') AND name NOT IN ('UserDict');"
    "DELETE FROM sqlite_sequence WHERE name NOT IN ('UserDict');"
    "PRAGMA writable_schema = 0;"
    "VACUUM;"
    "PRAGMA INTEGRITY_CHECK;";

inline constexpr const char *const SQL_VACUUM = "VACUUM;";
inline constexpr const char *const SQL_CHECKPOINT = "PRAGMA wal_checkpoint;";

class CorpusBase
{
  public:
    virtual ~CorpusBase() = default;

    virtual bool isEmpty() const = 0;
    virtual void dropAll() = 0;
    virtual void vacuum() = 0;
    virtual void dropTable(const char *name) = 0;
    virtual void dropIndex() = 0;
    virtual void preloadCache() = 0;
    virtual bool mergeDatabase(const std::string &dictFile) = 0;
    virtual void ensureIndexes() = 0;
    std::shared_ptr<SQLite::Database> getDatabase() const
    {
        return db;
    }

  protected:
    mutable bool isDBempty_ = true;
    std::shared_ptr<SQLite::Database> db;
};

class KAIWA_API CorpusAccessPoint : public CorpusBase
{
  public:
    using Ptr = std::shared_ptr<CorpusAccessPoint>;

  public:
    explicit CorpusAccessPoint(const std::string &dictFile = std::string());

    bool isEmpty() const override;
    void dropAll() override;
    void vacuum() override;
    void dropTable(const char *name) override;
    void dropIndex() override;
    void preloadCache() override;
    bool mergeDatabase(const std::string &dictFile) override;
    void ensureIndexes() override;

  private:
    CorpusAccessPoint(const CorpusAccessPoint &) = delete;
    CorpusAccessPoint &operator=(const CorpusAccessPoint &) = delete;
    CorpusAccessPoint(CorpusAccessPoint &&) = delete;
    CorpusAccessPoint &operator=(CorpusAccessPoint &&) = delete;
};

class CorpusBaseFactory
{
  public:
    static std::shared_ptr<CorpusBase> create(const std::string &dictFile = std::string())
    {
        return std::make_shared<CorpusAccessPoint>(dictFile);
    }
};
} // namespace Nihongo