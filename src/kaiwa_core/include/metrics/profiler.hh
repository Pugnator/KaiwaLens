/**
 * @file profiler.hh
 * @brief Per-call-site timing that is cheap enough to leave everywhere (#380).
 *
 * `RECORD_CALL()` at the top of a function records how often it ran, how long
 * it took inclusively, and how long it took EXCLUDING the instrumented
 * functions it called. That last column is the one that names a bottleneck:
 * with inclusive time alone the outermost function always wins, whatever is
 * actually slow underneath it.
 *
 * ## Why this was rewritten
 *
 * The previous version copied `__FUNCTION__` and the absolute `__FILE__` into
 * two `std::string`s per call, built a map key with a `stringstream` in the
 * destructor, and looked it up under one global mutex. On a function called
 * hundreds of times per hover that profiler cost more than the work it
 * measured, which is why it could never be switched on for everything - and it
 * never was: nothing in the tree defined `PROFILER_ENABLED`, so 663 call sites
 * produced no data for the life of the project.
 *
 * The hot path here does no allocation, takes no lock, and touches one static
 * per call site:
 *
 *   - the `Site` is a `constexpr`-constructed static, so it is initialised at
 *     load time with no thread-safe-static guard on every pass;
 *   - counters are relaxed atomics on that site, so threads do not serialise;
 *   - registration into the report list happens once, on a site's first hit;
 *   - self time comes from a `thread_local` accumulator, not a stack walk;
 *   - `steady_clock`, because `high_resolution_clock` on this toolchain is
 *     `system_clock` - not monotonic, and it moves when the wall clock does.
 *
 * ## Cost
 *
 * Two clock reads, a handful of relaxed atomic adds and two compare-exchanges
 * for min/max. `tests/cpp/metrics/tst_profiler.cc` measures the per-call
 * overhead and fails if it exceeds a stated bound, so this file cannot quietly
 * become the bottleneck again.
 *
 * ## Use
 *
 *     void expensive() { RECORD_CALL(); ... }
 *
 * One per scope. Compiled to nothing unless `PROFILER_ENABLED` is defined,
 * which `cmake -DKAIWA_PROFILING=ON` does; the types below always compile so a
 * reference to them is never a build error.
 */
#pragma once

#include "kaiwa_api.hh"

#include <atomic>
#include <cstdint>
#include <string>

namespace Kaiwa::Metrics
{

/// Histogram resolution: 8 exact buckets below 8 ns, then 4 per octave, which
/// puts every reported percentile within 25% of the truth. 168 covers a single
/// call of up to ~19 hours.
inline constexpr int32_t kBucketCount = 168;

/// Bucket for a duration in nanoseconds. Small values are exact; above that,
/// two significant bits of the magnitude.
KAIWA_API int32_t bucketIndex(std::uint64_t nanos) noexcept;

/// The smallest duration that lands in @p bucket — the value a percentile
/// read out of the histogram reports.
KAIWA_API std::uint64_t bucketLowerBound(int32_t bucket) noexcept;

/**
 * @brief One instrumented call site.
 *
 * Constructed once per site as a `constexpr` static. Every member that changes
 * is an atomic, so a site is shared across threads without a lock; the
 * counters are relaxed because a report is a summary, not a synchronisation
 * point.
 */
struct Site
{
    constexpr Site(const char *fn, const char *fileName, int32_t lineNo) noexcept
        : function(fn), file(fileName), line(lineNo)
    {
    }

    Site(const Site &) = delete;
    Site &operator=(const Site &) = delete;
    Site(Site &&) = delete;
    Site &operator=(Site &&) = delete;

    const char *function;
    const char *file;
    int32_t line;

    std::atomic<std::uint64_t> calls{0};
    std::atomic<std::uint64_t> inclusiveNanos{0};
    /// Inclusive minus the time spent inside nested instrumented calls.
    std::atomic<std::uint64_t> selfNanos{0};
    std::atomic<std::uint64_t> minNanos{UINT64_MAX};
    std::atomic<std::uint64_t> maxNanos{0};
    std::atomic<std::uint64_t> buckets[kBucketCount]{};

    /// Set on first hit, when the site adds itself to the report list.
    std::atomic<bool> registered{false};
    /// Report list, threaded through the sites themselves — no container, so
    /// no allocation and no fixed capacity.
    std::atomic<Site *> next{nullptr};
};

/// Record one completed call. Public because the timer is the only caller and
/// tests drive it directly.
KAIWA_API void record(Site &site, std::uint64_t inclusiveNanos, std::uint64_t childNanos) noexcept;

/// The histogram's reading at @p fraction (0.5 = p50) of @p calls, as the
/// reports print it.
KAIWA_API std::uint64_t percentile(const Site &site, std::uint64_t calls, double fraction) noexcept;

/**
 * @brief Times its scope and reports to @p site on destruction.
 *
 * Nesting: each timer stashes the enclosing frame's child total, zeroes it,
 * and on exit adds its own elapsed time to the restored value. The enclosing
 * frame therefore learns exactly how much of its time was spent in
 * instrumented children, which is what makes self time possible without a
 * stack.
 */
class ScopedTimer
{
  public:
    KAIWA_API explicit ScopedTimer(Site &site) noexcept;
    KAIWA_API ~ScopedTimer() noexcept;

    ScopedTimer(const ScopedTimer &) = delete;
    ScopedTimer &operator=(const ScopedTimer &) = delete;
    ScopedTimer(ScopedTimer &&) = delete;
    ScopedTimer &operator=(ScopedTimer &&) = delete;

  private:
    Site &site_;
    std::uint64_t started_;
    std::uint64_t savedChildNanos_;
};

/* ── Reporting ─────────────────────────────────────────────────────────── */

/// Zero every site, so one action can be profiled on its own.
KAIWA_API void reset() noexcept;

/// Number of sites hit at least once.
KAIWA_API std::size_t siteCount() noexcept;

/// True when the build actually records anything.
KAIWA_API bool enabled() noexcept;

/// Human-readable report, sorted by self time. Returns false when the file
/// could not be written, or when nothing was recorded.
KAIWA_API bool dumpText(const std::string &path);

/// The same data as CSV: site, calls, inclusive, self, avg, min, max, p50,
/// p95, share of total self time.
KAIWA_API bool dumpCsv(const std::string &path);

/// Write `<basePath>.txt` and `<basePath>.csv`. True when either was written.
KAIWA_API bool dump(const std::string &basePath);

} // namespace Kaiwa::Metrics

/* ── The macro ─────────────────────────────────────────────────────────────
 *
 * Two levels of indirection so `__LINE__` expands before it is pasted: the
 * previous version pasted first and declared every timer as the literal
 * identifier `timer__LINE__`, so the line number never reached the name and a
 * second call in one scope was a redeclaration error.
 */
#define KAIWA_METRICS_CONCAT_IMPL(a, b) a##b
#define KAIWA_METRICS_CONCAT(a, b) KAIWA_METRICS_CONCAT_IMPL(a, b)

#if defined(PROFILER_ENABLED)
#define RECORD_CALL()                                                                                                  \
    static ::Kaiwa::Metrics::Site KAIWA_METRICS_CONCAT(kaiwaMetricsSite_, __LINE__){__func__, __FILE__, __LINE__};     \
    ::Kaiwa::Metrics::ScopedTimer KAIWA_METRICS_CONCAT(kaiwaMetricsTimer_, __LINE__)                                   \
    {                                                                                                                  \
        KAIWA_METRICS_CONCAT(kaiwaMetricsSite_, __LINE__)                                                              \
    }
#else
#define RECORD_CALL() ((void)0)
#endif
