/**
 * @file tst_profiler.cc
 * @brief The profiler must stay cheap enough to leave everywhere (#380).
 *
 * The old one could not be: it copied two std::strings per call, built a map
 * key with a stringstream in the destructor, and took a global mutex — so
 * instrumenting a function called hundreds of times per hover would have
 * profiled the profiler. Nothing measured that, and nothing noticed that no
 * build defined PROFILER_ENABLED at all, so 663 call sites produced no data
 * for years.
 *
 * These tests drive Site and ScopedTimer directly rather than through
 * RECORD_CALL(), so they measure the real thing in an ordinary build.
 */
#include "metrics/profiler.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

using Kaiwa::Metrics::bucketIndex;
using Kaiwa::Metrics::bucketLowerBound;
using Kaiwa::Metrics::kBucketCount;
using Kaiwa::Metrics::ScopedTimer;
using Kaiwa::Metrics::Site;

namespace
{
std::uint64_t nowNanos()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}
} // namespace

/* ── The histogram ─────────────────────────────────────────────────────── */

TEST(ProfilerHistogram, EveryBucketContainsTheValuesItClaims)
{
    // The property a percentile depends on: a value's bucket must start at or
    // below it, and the next bucket must start above it. Without this the
    // reported p95 is simply a wrong number wearing a percentile's name.
    for (std::uint64_t value : {0ULL, 1ULL, 7ULL, 8ULL, 9ULL, 10ULL, 63ULL, 64ULL, 1'000ULL, 1'024ULL, 9'999ULL,
                                1'000'000ULL, 1'048'576ULL, 999'999'999ULL, 4'000'000'000ULL})
    {
        const int bucket = bucketIndex(value);
        ASSERT_GE(bucket, 0) << value;
        ASSERT_LT(bucket, kBucketCount) << value;
        EXPECT_LE(bucketLowerBound(bucket), value) << "bucket starts above its own value: " << value;
        if (bucket + 1 < kBucketCount)
        {
            EXPECT_GT(bucketLowerBound(bucket + 1), value) << "value belongs in a later bucket: " << value;
        }
    }
}

TEST(ProfilerHistogram, IsMonotonic)
{
    // A larger duration can never land in an earlier bucket, or the histogram
    // would report percentiles that run backwards.
    int previous = -1;
    for (std::uint64_t value = 0; value < 100'000; value += 7)
    {
        const int bucket = bucketIndex(value);
        EXPECT_GE(bucket, previous) << "bucket went backwards at " << value;
        previous = bucket;
    }
}

TEST(ProfilerHistogram, ResolutionIsWithinTwentyFivePercent)
{
    // The claim the report prints. Buckets carry two significant bits, so the
    // gap between consecutive lower bounds is never more than a quarter of the
    // value.
    for (int bucket = 8; bucket + 1 < kBucketCount && bucketLowerBound(bucket) < (1ULL << 40); ++bucket)
    {
        const double lower = static_cast<double>(bucketLowerBound(bucket));
        const double upper = static_cast<double>(bucketLowerBound(bucket + 1));
        EXPECT_LE(upper - lower, lower * 0.25 + 1.0) << "bucket " << bucket << " is coarser than advertised";
    }
}

/* ── Recording ─────────────────────────────────────────────────────────── */

TEST(ProfilerSite, CountsAndAccumulates)
{
    static Site site{"CountsAndAccumulates", __FILE__, __LINE__};
    Kaiwa::Metrics::record(site, 1000, 0);
    Kaiwa::Metrics::record(site, 3000, 0);

    EXPECT_EQ(site.calls.load(), 2u);
    EXPECT_EQ(site.inclusiveNanos.load(), 4000u);
    EXPECT_EQ(site.selfNanos.load(), 4000u);
    EXPECT_EQ(site.minNanos.load(), 1000u);
    EXPECT_EQ(site.maxNanos.load(), 3000u);
}

TEST(ProfilerSite, SelfTimeExcludesChildren)
{
    // The column that names a bottleneck. With inclusive time alone the
    // outermost function always wins, whatever is slow underneath it.
    static Site site{"SelfTimeExcludesChildren", __FILE__, __LINE__};
    Kaiwa::Metrics::record(site, 1000, 900);
    EXPECT_EQ(site.inclusiveNanos.load(), 1000u);
    EXPECT_EQ(site.selfNanos.load(), 100u);
}

TEST(ProfilerSite, ChildTimeLongerThanTheCallDoesNotUnderflow)
{
    // Clock granularity can make a child's total round up past its parent's.
    // Unsigned subtraction would turn that into 18 quintillion nanoseconds at
    // the top of the report.
    static Site site{"NoUnderflow", __FILE__, __LINE__};
    Kaiwa::Metrics::record(site, 100, 500);
    EXPECT_EQ(site.selfNanos.load(), 0u);
}

TEST(ProfilerTimer, NestedTimersAttributeTimeToTheInnerCall)
{
    static Site outer{"outer", __FILE__, __LINE__};
    static Site inner{"inner", __FILE__, __LINE__};
    {
        ScopedTimer outerTimer(outer);
        {
            ScopedTimer innerTimer(inner);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    ASSERT_EQ(outer.calls.load(), 1u);
    ASSERT_EQ(inner.calls.load(), 1u);
    // The inner call did the sleeping, so the outer frame's SELF time must be
    // a small fraction of its inclusive time.
    EXPECT_GT(inner.selfNanos.load(), 10'000'000u) << "the inner call should own the time it spent";
    EXPECT_LT(outer.selfNanos.load(), inner.selfNanos.load() / 2)
        << "the enclosing frame is being charged for its child's work";
    EXPECT_GE(outer.inclusiveNanos.load(), inner.inclusiveNanos.load());
}

TEST(ProfilerTimer, SiblingTimersEachOwnTheirTime)
{
    static Site parent{"parent", __FILE__, __LINE__};
    static Site childA{"childA", __FILE__, __LINE__};
    static Site childB{"childB", __FILE__, __LINE__};
    {
        ScopedTimer parentTimer(parent);
        {
            ScopedTimer a(childA);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        {
            ScopedTimer b(childB);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    // Both children must be subtracted from the parent, not just the last one:
    // the accumulator has to survive across sibling scopes.
    EXPECT_LT(parent.selfNanos.load(), 10'000'000u) << "the parent kept one of its children's time";
}

/* ── Cost ──────────────────────────────────────────────────────────────── */

TEST(ProfilerTimer, PerCallOverheadStaysUnderTheStatedBound)
{
    // This is the test that makes "instrument every function" a defensible
    // plan. The bound is deliberately loose - it runs on shared CI hardware
    // and must not fail on noise - but it is orders of magnitude below the
    // string-copying, mutex-taking version this replaced, and it would catch
    // an allocation or a lock creeping back into the hot path.
    static Site site{"overhead", __FILE__, __LINE__};
    constexpr int kIterations = 200'000;

    const std::uint64_t started = nowNanos();
    for (int i = 0; i < kIterations; ++i)
    {
        ScopedTimer timer(site);
    }
    const std::uint64_t elapsed = nowNanos() - started;
    const double perCallNs = static_cast<double>(elapsed) / kIterations;

    std::printf("[profiler] %.1f ns per instrumented call\n", perCallNs);
    EXPECT_LT(perCallNs, 500.0) << "the profiler is becoming the thing it measures: " << perCallNs << " ns per call";
    EXPECT_EQ(site.calls.load(), static_cast<std::uint64_t>(kIterations));
}

TEST(ProfilerTimer, ThreadsDoNotSerialiseOnEachOther)
{
    // The old profiler funnelled every thread through one mutex, so it changed
    // the concurrency it was supposed to be observing. Four threads hammering
    // one site must all get their counts through.
    static Site site{"threaded", __FILE__, __LINE__};
    constexpr int kPerThread = 20'000;
    constexpr int kThreads = 4;

    std::vector<std::thread> workers;
    workers.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t)
    {
        workers.emplace_back(
            []
            {
                for (int i = 0; i < kPerThread; ++i)
                {
                    ScopedTimer timer(site);
                }
            });
    }
    for (auto &worker : workers)
    {
        worker.join();
    }
    EXPECT_EQ(site.calls.load(), static_cast<std::uint64_t>(kThreads) * kPerThread);
}

TEST(Profiler, ReportsWhetherTheBuildRecordsAnything)
{
    // A build without PROFILER_ENABLED still compiles every type here; what it
    // does not do is record. Saying so is the difference between "no hot spots"
    // and "no data".
#if defined(PROFILER_ENABLED)
    EXPECT_TRUE(Kaiwa::Metrics::enabled());
#else
    EXPECT_FALSE(Kaiwa::Metrics::enabled());
#endif
}
