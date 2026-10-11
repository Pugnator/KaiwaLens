#pragma once
#include "kaiwa_api.hh"
#include <chrono>
#include <cstdint>
#include <mutex>
#include <unordered_set>

struct sqlite3;
namespace Kaiwa::Metrics
{
struct SqlMetrics
{
    uint64_t statements = 0, profileNanos = 0, cachedPrepares = 0, prepareNanos = 0, reprepares = 0;
    uint64_t lockWaitNanos = 0, lockHeldNanos = 0;
};
// Opt-in at process start: KAIWA_SQL_TRACE=1. No SQL text or bindings are logged.
KAIWA_API bool sqlTraceEnabled() noexcept;
KAIWA_API void installSqlTrace(sqlite3 *db);
KAIWA_API void recordSqlPrepare(uint64_t nanos) noexcept;
KAIWA_API void recordSqlLock(uint64_t wait, uint64_t held) noexcept;
class KAIWA_API SqlRequestScope
{
  public:
    explicit SqlRequestScope(const char *label);
    ~SqlRequestScope();
    SqlRequestScope(const SqlRequestScope &) = delete;
    SqlRequestScope &operator=(const SqlRequestScope &) = delete;
    SqlMetrics metrics() const
    {
        return metrics_;
    }
    // Internal callback access; the current request belongs to this thread.
    static SqlRequestScope *current() noexcept;
    SqlMetrics &counters() noexcept
    {
        return metrics_;
    }
    void statementStarted(void *statement);
    void statementFinished(void *statement, uint64_t nanos, uint64_t reprepares);

  private:
    const char *label_;
    SqlRequestScope *parent_ = nullptr;
    SqlMetrics metrics_;
    std::unordered_set<void *> activeStatements_;
};
class KAIWA_API SqlLock
{
  public:
    explicit SqlLock(std::mutex &mutex);
    ~SqlLock();
    SqlLock(SqlLock &&) = default;
    SqlLock(const SqlLock &) = delete;

  private:
    std::unique_lock<std::mutex> lock_;
    std::chrono::steady_clock::time_point acquired_;
    uint64_t wait_ = 0;
    bool traced_ = false;
};
} // namespace Kaiwa::Metrics
