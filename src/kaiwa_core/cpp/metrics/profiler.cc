/**
 * @file profiler.cc
 * @brief The registry and the reports (#380).
 *
 * Everything expensive lives here rather than in the header: the previous
 * version pulled <iostream>, <sstream>, <fstream>, <random> and <stack> into
 * all 70 translation units that include it, two of which it never used.
 */
#include "metrics/profiler.hh"

#include <cinttypes>
#include <cstdint>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <vector>

namespace Kaiwa::Metrics
{
namespace
{
/// Head of the intrusive list of sites that have been hit.
std::atomic<Site *> g_head{nullptr};

/// Time spent inside instrumented calls made by the frame currently running on
/// this thread. Per thread, so two threads never account for each other.
thread_local std::uint64_t t_childNanos = 0;

std::uint64_t nowNanos() noexcept
{
    // steady_clock, not high_resolution_clock: on this toolchain the latter is
    // an alias for system_clock, which is not monotonic and jumps when the
    // wall clock is adjusted.
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void registerSite(Site &site) noexcept
{
    // Once per site, ever. Relaxed load first so the common path is a plain
    // read rather than a locked exchange.
    if (site.registered.load(std::memory_order_relaxed))
    {
        return;
    }
    if (site.registered.exchange(true, std::memory_order_acq_rel))
    {
        return;
    }
    Site *head = g_head.load(std::memory_order_relaxed);
    do
    {
        site.next.store(head, std::memory_order_relaxed);
    } while (!g_head.compare_exchange_weak(head, &site, std::memory_order_release, std::memory_order_relaxed));
}

void storeMin(std::atomic<std::uint64_t> &target, std::uint64_t value) noexcept
{
    std::uint64_t current = target.load(std::memory_order_relaxed);
    while (value < current && !target.compare_exchange_weak(current, value, std::memory_order_relaxed))
    {
    }
}

void storeMax(std::atomic<std::uint64_t> &target, std::uint64_t value) noexcept
{
    std::uint64_t current = target.load(std::memory_order_relaxed);
    while (value > current && !target.compare_exchange_weak(current, value, std::memory_order_relaxed))
    {
    }
}

struct Row
{
    const Site *site;
    std::uint64_t calls;
    std::uint64_t inclusive;
    std::uint64_t self;
    std::uint64_t min;
    std::uint64_t max;
    std::uint64_t p50;
    std::uint64_t p95;
};

} // namespace

/// The bucket lower bound at or below which @p fraction of calls fall.
std::uint64_t percentile(const Site &site, std::uint64_t calls, double fraction) noexcept
{
    if (calls == 0)
    {
        return 0;
    }
    // At least one call, and rounded up: with one call recorded, p50 and
    // p95 are that call - not the empty bucket zero, which a single slow
    // call used to report as 0.0 us.
    const auto wanted = static_cast<double>(calls) * fraction;
    auto target = static_cast<std::uint64_t>(wanted);
    target += static_cast<double>(target) < wanted ? 1 : 0;
    target = target == 0 ? 1 : target;
    std::uint64_t seen = 0;
    for (int32_t i = 0; i < kBucketCount; ++i)
    {
        seen += site.buckets[i].load(std::memory_order_relaxed);
        if (seen >= target)
        {
            return bucketLowerBound(i);
        }
    }
    return site.maxNanos.load(std::memory_order_relaxed);
}

namespace
{
std::vector<Row> collect()
{
    std::vector<Row> rows;
    for (const Site *site = g_head.load(std::memory_order_acquire); site != nullptr;
         site = site->next.load(std::memory_order_relaxed))
    {
        const std::uint64_t calls = site->calls.load(std::memory_order_relaxed);
        if (calls == 0)
        {
            continue;
        }
        Row row{};
        row.site = site;
        row.calls = calls;
        row.inclusive = site->inclusiveNanos.load(std::memory_order_relaxed);
        row.self = site->selfNanos.load(std::memory_order_relaxed);
        row.min = site->minNanos.load(std::memory_order_relaxed);
        row.max = site->maxNanos.load(std::memory_order_relaxed);
        row.p50 = percentile(*site, calls, 0.50);
        row.p95 = percentile(*site, calls, 0.95);
        rows.push_back(row);
    }
    // Self time descending: the function that actually spends the time, not
    // the one that happens to enclose it.
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.self > b.self; });
    return rows;
}

/// Trim a compile-time path down to something a report can show.
const char *shortFile(const char *path) noexcept
{
    const char *out = path;
    for (const char *p = path; *p != '\0'; ++p)
    {
        if (*p == '/' || *p == '\\')
        {
            out = p + 1;
        }
    }
    return out;
}

double toMs(std::uint64_t nanos) noexcept
{
    return static_cast<double>(nanos) / 1'000'000.0;
}
} // namespace

int32_t bucketIndex(std::uint64_t nanos) noexcept
{
    // Below 8 ns every value gets its own bucket; there is nothing to
    // approximate and the arithmetic below needs a leading bit to work with.
    if (nanos < 8)
    {
        return static_cast<int32_t>(nanos);
    }
    int32_t exponent = 63;
    while (exponent > 0 && ((nanos >> exponent) & 1U) == 0)
    {
        --exponent;
    }
    // Two significant bits after the leading one: bucket width is 25% of the
    // value, so a reported percentile is never more than that far out.
    const auto significand = static_cast<int32_t>((nanos >> (exponent - 2)) & 0x3U);
    const int32_t index = 8 + ((exponent - 3) * 4) + significand;
    return index < kBucketCount ? index : kBucketCount - 1;
}

std::uint64_t bucketLowerBound(int32_t bucket) noexcept
{
    if (bucket < 0)
    {
        return 0;
    }
    if (bucket < 8)
    {
        return static_cast<std::uint64_t>(bucket);
    }
    const int32_t exponent = 3 + ((bucket - 8) / 4);
    const auto significand = static_cast<std::uint64_t>((bucket - 8) % 4);
    return (4U + significand) << (exponent - 2);
}

void record(Site &site, std::uint64_t inclusiveNanos, std::uint64_t childNanos) noexcept
{
    registerSite(site);
    const std::uint64_t self = inclusiveNanos > childNanos ? inclusiveNanos - childNanos : 0;

    site.calls.fetch_add(1, std::memory_order_relaxed);
    site.inclusiveNanos.fetch_add(inclusiveNanos, std::memory_order_relaxed);
    site.selfNanos.fetch_add(self, std::memory_order_relaxed);
    storeMin(site.minNanos, inclusiveNanos);
    storeMax(site.maxNanos, inclusiveNanos);
    site.buckets[bucketIndex(inclusiveNanos)].fetch_add(1, std::memory_order_relaxed);
}

ScopedTimer::ScopedTimer(Site &site) noexcept : site_(site), started_(nowNanos()), savedChildNanos_(t_childNanos)
{
    // This frame starts with no children of its own; whatever the enclosing
    // frame had accumulated is restored on the way out.
    t_childNanos = 0;
}

ScopedTimer::~ScopedTimer() noexcept
{
    const std::uint64_t elapsed = nowNanos() - started_;
    const std::uint64_t children = t_childNanos;
    record(site_, elapsed, children);
    // The enclosing frame's children now include this whole call.
    t_childNanos = savedChildNanos_ + elapsed;
}

void reset() noexcept
{
    for (Site *site = g_head.load(std::memory_order_acquire); site != nullptr;
         site = site->next.load(std::memory_order_relaxed))
    {
        site->calls.store(0, std::memory_order_relaxed);
        site->inclusiveNanos.store(0, std::memory_order_relaxed);
        site->selfNanos.store(0, std::memory_order_relaxed);
        site->minNanos.store(UINT64_MAX, std::memory_order_relaxed);
        site->maxNanos.store(0, std::memory_order_relaxed);
        for (int32_t i = 0; i < kBucketCount; ++i)
        {
            site->buckets[i].store(0, std::memory_order_relaxed);
        }
    }
}

std::size_t siteCount() noexcept
{
    std::size_t count = 0;
    for (const Site *site = g_head.load(std::memory_order_acquire); site != nullptr;
         site = site->next.load(std::memory_order_relaxed))
    {
        if (site->calls.load(std::memory_order_relaxed) != 0)
        {
            ++count;
        }
    }
    return count;
}

bool enabled() noexcept
{
#if defined(PROFILER_ENABLED)
    return true;
#else
    return false;
#endif
}

bool dumpText(const std::string &path)
{
    const auto rows = collect();
    if (rows.empty())
    {
        return false;
    }
    std::ofstream out(path);
    if (!out.is_open())
    {
        return false;
    }

    std::uint64_t totalSelf = 0;
    for (const auto &row : rows)
    {
        totalSelf += row.self;
    }

    out << "===== Profiling report =====\n";
    out << "sites: " << rows.size() << "   total self time: " << toMs(totalSelf) << " ms\n";
    out << "self  = time in this function, excluding instrumented calls it made\n";
    out << "incl  = time in this function, including them\n";
    out << "p50/p95 are histogram lower bounds, accurate to 25%\n\n";

    char line[512];
    (void)std::snprintf(line, sizeof(line), "%-46s %10s %8s %12s %12s %10s %10s %10s\n", "site", "calls", "self%",
                        "self ms", "incl ms", "avg us", "p50 us", "p95 us");
    out << line;

    for (const auto &row : rows)
    {
        char name[256];
        (void)std::snprintf(name, sizeof(name), "%s (%s:%d)", row.site->function, shortFile(row.site->file),
                            row.site->line);
        const double share =
            totalSelf > 0 ? (100.0 * static_cast<double>(row.self) / static_cast<double>(totalSelf)) : 0.0;
        const double avgUs = static_cast<double>(row.inclusive) / static_cast<double>(row.calls) / 1000.0;
        (void)std::snprintf(line, sizeof(line), "%-46.46s %10" PRIu64 " %7.1f%% %12.3f %12.3f %10.1f %10.1f %10.1f\n",
                            name, static_cast<uint64_t>(row.calls), share, toMs(row.self), toMs(row.inclusive), avgUs,
                            static_cast<double>(row.p50) / 1000.0, static_cast<double>(row.p95) / 1000.0);
        out << line;
    }
    return true;
}

bool dumpCsv(const std::string &path)
{
    const auto rows = collect();
    if (rows.empty())
    {
        return false;
    }
    std::ofstream out(path);
    if (!out.is_open())
    {
        return false;
    }

    std::uint64_t totalSelf = 0;
    for (const auto &row : rows)
    {
        totalSelf += row.self;
    }

    out << "function,file,line,calls,self_ns,inclusive_ns,avg_ns,min_ns,max_ns,p50_ns,p95_ns,self_share_pct\n";
    for (const auto &row : rows)
    {
        const double share =
            totalSelf > 0 ? (100.0 * static_cast<double>(row.self) / static_cast<double>(totalSelf)) : 0.0;
        out << row.site->function << ',' << shortFile(row.site->file) << ',' << row.site->line << ',' << row.calls
            << ',' << row.self << ',' << row.inclusive << ',' << (row.inclusive / row.calls) << ',' << row.min << ','
            << row.max << ',' << row.p50 << ',' << row.p95 << ',' << share << '\n';
    }
    return true;
}

bool dump(const std::string &basePath)
{
    const bool text = dumpText(basePath + ".txt");
    const bool csv = dumpCsv(basePath + ".csv");
    return text || csv;
}

} // namespace Kaiwa::Metrics
