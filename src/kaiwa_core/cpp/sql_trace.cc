#include "metrics/sql_trace.hh"
#include "metrics/profiler.hh"
#include "logger/log.hpp"
#include <sqlite3.h>
#include <cstdlib>
#include <string_view>

namespace Kaiwa::Metrics
{
namespace
{
thread_local SqlRequestScope *request = nullptr;
uint64_t nanos(std::chrono::steady_clock::duration duration)
{
    RECORD_CALL();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count());
}
int trace(unsigned event, void *, void *statement, void *elapsed) noexcept
{
    if (request)
    {
        auto &m = request->counters();
        if (event == SQLITE_TRACE_STMT)
        {
            ++m.statements;
            try
            {
                request->statementStarted(statement);
            }
            catch (...)
            {
                // Diagnostic allocation failure must not cross SQLite's C API.
            }
        }
        else if (event == SQLITE_TRACE_PROFILE)
        {
            request->statementFinished(statement, *static_cast<sqlite3_uint64 *>(elapsed),
                                       static_cast<uint64_t>(sqlite3_stmt_status(static_cast<sqlite3_stmt *>(statement),
                                                                                 SQLITE_STMTSTATUS_REPREPARE, 1)));
        }
    }
    else if (event == SQLITE_TRACE_PROFILE)
    {
        // Clear counters for work outside a request as well.
        sqlite3_stmt_status(static_cast<sqlite3_stmt *>(statement), SQLITE_STMTSTATUS_REPREPARE, 1);
    }
    return 0;
}
void add(SqlMetrics &a, const SqlMetrics &b)
{
    RECORD_CALL();
    a.statements += b.statements;
    a.profileNanos += b.profileNanos;
    a.cachedPrepares += b.cachedPrepares;
    a.prepareNanos += b.prepareNanos;
    a.reprepares += b.reprepares;
    a.lockWaitNanos += b.lockWaitNanos;
    a.lockHeldNanos += b.lockHeldNanos;
}
} // namespace
bool sqlTraceEnabled() noexcept
{
    static const bool enabled = []
    {
        const char *value = std::getenv("KAIWA_SQL_TRACE");
        return value && std::string_view(value) == "1";
    }();
    return enabled;
}
void installSqlTrace(sqlite3 *db)
{
    RECORD_CALL();
    if (sqlTraceEnabled())
    {
        sqlite3_trace_v2(db, SQLITE_TRACE_STMT | SQLITE_TRACE_PROFILE, trace, nullptr);
    }
}
SqlRequestScope::SqlRequestScope(const char *label) : label_(label)
{
    RECORD_CALL();
    if (sqlTraceEnabled())
    {
        parent_ = request;
        request = this;
    }
}
SqlRequestScope::~SqlRequestScope()
{
    if (!sqlTraceEnabled())
    {
        return;
    }
    request = parent_;
    if (parent_)
    {
        add(parent_->metrics_, metrics_);
    }
    LOG_INFO("SQL request {}: statements={} profile_ns={} cached_prepares={} prepare_ns={} reprepares={} "
             "lock_wait_ns={} lock_held_ns={}\n",
             label_, metrics_.statements, metrics_.profileNanos, metrics_.cachedPrepares, metrics_.prepareNanos,
             metrics_.reprepares, metrics_.lockWaitNanos, metrics_.lockHeldNanos);
}
SqlRequestScope *SqlRequestScope::current() noexcept
{
    return request;
}
void SqlRequestScope::statementStarted(void *statement)
{
    RECORD_CALL();
    activeStatements_.insert(statement);
}
void SqlRequestScope::statementFinished(void *statement, uint64_t elapsed, uint64_t reprepares)
{
    RECORD_CALL();
    for (auto *owner = this; owner; owner = owner->parent_)
    {
        if (owner->activeStatements_.erase(statement))
        {
            owner->metrics_.profileNanos += elapsed;
            owner->metrics_.reprepares += reprepares;
            return;
        }
    }
    // Cached cursors may finish/reset in a later request. Never attribute
    // their lifetime (including idle time between requests) to that request.
}
void recordSqlPrepare(uint64_t elapsed) noexcept
{
    if (request)
    {
        ++request->counters().cachedPrepares;
        request->counters().prepareNanos += elapsed;
    }
}
void recordSqlLock(uint64_t wait, uint64_t held) noexcept
{
    if (request)
    {
        request->counters().lockWaitNanos += wait;
        request->counters().lockHeldNanos += held;
    }
}
SqlLock::SqlLock(std::mutex &mutex) : lock_(mutex, std::defer_lock), traced_(sqlTraceEnabled())
{
    RECORD_CALL();
    const auto before = traced_ ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    lock_.lock();
    if (traced_)
    {
        acquired_ = std::chrono::steady_clock::now();
        wait_ = nanos(acquired_ - before);
    }
}
SqlLock::~SqlLock()
{
    if (traced_ && lock_.owns_lock())
    {
        recordSqlLock(wait_, nanos(std::chrono::steady_clock::now() - acquired_));
    }
}
} // namespace Kaiwa::Metrics
