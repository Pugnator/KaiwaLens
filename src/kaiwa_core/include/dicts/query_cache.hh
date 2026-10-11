#pragma once
// ─── QueryCache: prepared-statement cache + LRU result cache ─────────────
//
// PreparedStatementCache  – keeps compiled SQLite::Statement objects alive
//                          across calls, keyed by the SQL string pointer.
// LRUCache<K,V>           – bounded associative cache with LRU eviction.
//
// Both are single-threaded; guard externally if shared across threads.
// ─────────────────────────────────────────────────────────────────────────

#include "metrics/sql_trace.hh"
#include <unordered_map>
#include <list>
#include <string>
#include <memory>
#include <optional>
#include <cstddef>
#include <SQLiteCpp/SQLiteCpp.h>

namespace Nihongo
{
// ─── Prepared-Statement cache ───────────────────────────────────────
// Caches compiled SQLite::Statement objects; callers must reset() before reuse.
class PreparedStatementCache
{
  public:
    SQLite::Statement &get(SQLite::Database &db, const char *sql)
    {
        if (auto it = stmts_.find(sql); it != stmts_.end())
        {
            it->second->reset();
            it->second->clearBindings();
            return *it->second;
        }
        const bool traced = Kaiwa::Metrics::sqlTraceEnabled();
        const auto start = traced ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        auto statement = std::make_unique<SQLite::Statement>(db, sql);
        if (traced)
        {
            Kaiwa::Metrics::recordSqlPrepare(static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start)
                    .count()));
        }
        auto [ins, _] = stmts_.emplace(sql, std::move(statement));
        return *ins->second;
    }

    void clear()
    {
        stmts_.clear();
    }

  private:
    std::unordered_map<const char *, std::unique_ptr<SQLite::Statement>> stmts_;
};

// ─── LRU cache ─────────────────────────────────────────────────────
//
//  Bounded map with least-recently-used eviction.
//
template <typename Key, typename Value> class LRUCache
{
  public:
    explicit LRUCache(std::size_t capacity = 1024) : capacity_(capacity)
    {
    }

    std::optional<Value> get(const Key &key)
    {
        auto it = map_.find(key);
        if (it == map_.end())
        {
            return std::nullopt;
        }
        order_.splice(order_.begin(), order_, it->second);
        return it->second->second;
    }

    void put(const Key &key, Value value)
    {
        if (auto it = map_.find(key); it != map_.end())
        {
            it->second->second = std::move(value);
            order_.splice(order_.begin(), order_, it->second);
            return;
        }
        if (map_.size() >= capacity_)
        {
            auto &back = order_.back();
            map_.erase(back.first);
            order_.pop_back();
        }
        order_.emplace_front(key, std::move(value));
        map_[key] = order_.begin();
    }

    void clear()
    {
        map_.clear();
        order_.clear();
    }

    [[nodiscard]] std::size_t size() const
    {
        return map_.size();
    }

  private:
    using ListType = std::list<std::pair<Key, Value>>;
    ListType order_;
    std::unordered_map<Key, typename ListType::iterator> map_;
    std::size_t capacity_;
};

// Convenience: cache that maps string → vector<string> (for by-id lookups)
using StringVecCache = LRUCache<uint32_t, std::vector<std::string>>;
using IdVecCache = LRUCache<std::string, std::vector<uint32_t>>;
using UintCache = LRUCache<uint32_t, uint32_t>;
} // namespace Nihongo
