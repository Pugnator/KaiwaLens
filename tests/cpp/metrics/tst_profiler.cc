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
#include "metrics/profiler.hh"

#include <gtest/gtest.h>

#include <algorithm>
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

/// The counters a test cares about, read before and after the work.
///
/// Every Site in this file is static - it has to be, the registry keeps a
/// pointer to it for the report - and --gtest_repeat runs the same test body
/// again in the same process. An absolute expectation such as "calls == 2"
/// therefore held on the first pass and failed on the second with 4, and
/// on the third with 6 (repo review 2026-09-14, R06). Deltas are true on
/// every pass; min and max are checked with <= and >=, which repeats leave
/// true as well.
struct Counters
{
    std::uint64_t calls;
    std::uint64_t inclusive;
    std::uint64_t self;

    static Counters of(const Site &site)
    {
        return {site.calls.load(), site.inclusiveNanos.load(), site.selfNanos.load()};
    }
    Counters since(const Counters &before) const
    {
        return {calls - before.calls, inclusive - before.inclusive, self - before.self};
    }
};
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
        const int32_t bucket = bucketIndex(value);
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
    int32_t previous = -1;
    for (std::uint64_t value = 0; value < 100'000; value += 7)
    {
        const int32_t bucket = bucketIndex(value);
        EXPECT_GE(bucket, previous) << "bucket went backwards at " << value;
        previous = bucket;
    }
}

TEST(ProfilerHistogram, ResolutionIsWithinTwentyFivePercent)
{
    // The claim the report prints. Buckets carry two significant bits, so the
    // gap between consecutive lower bounds is never more than a quarter of the
    // value.
    for (int32_t bucket = 8; bucket + 1 < kBucketCount && bucketLowerBound(bucket) < (1ULL << 40); ++bucket)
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
    const Counters before = Counters::of(site);
    Kaiwa::Metrics::record(site, 1000, 0);
    Kaiwa::Metrics::record(site, 3000, 0);
    const Counters delta = Counters::of(site).since(before);

    EXPECT_EQ(delta.calls, 2u);
    EXPECT_EQ(delta.inclusive, 4000u);
    EXPECT_EQ(delta.self, 4000u);
    EXPECT_LE(site.minNanos.load(), 1000u);
    EXPECT_GE(site.maxNanos.load(), 3000u);
}

TEST(ProfilerSite, PercentilesOfOneCallAreThatCall)
{
    // A site hit once reported p50 and p95 of 0.0 us: the target count
    // rounded down to zero calls, which bucket zero already satisfies.
    // Static: the registry keeps a pointer to every site it has seen. Every
    // call lands in one bucket, so a --gtest_repeat pass reads the same.
    static Site site{"PercentilesOfOneCall", __FILE__, __LINE__};
    Kaiwa::Metrics::record(site, 5'000'000, 0);
    const std::uint64_t calls = site.calls.load();
    const std::uint64_t lower = bucketLowerBound(bucketIndex(5'000'000));
    EXPECT_GT(lower, 0u);
    EXPECT_EQ(Kaiwa::Metrics::percentile(site, calls, 0.50), lower);
    EXPECT_EQ(Kaiwa::Metrics::percentile(site, calls, 0.95), lower);
}

TEST(ProfilerSite, SelfTimeExcludesChildren)
{
    // The column that names a bottleneck. With inclusive time alone the
    // outermost function always wins, whatever is slow underneath it.
    static Site site{"SelfTimeExcludesChildren", __FILE__, __LINE__};
    const Counters before = Counters::of(site);
    Kaiwa::Metrics::record(site, 1000, 900);
    const Counters delta = Counters::of(site).since(before);
    EXPECT_EQ(delta.inclusive, 1000u);
    EXPECT_EQ(delta.self, 100u);
}

TEST(ProfilerSite, ChildTimeLongerThanTheCallDoesNotUnderflow)
{
    // Clock granularity can make a child's total round up past its parent's.
    // Unsigned subtraction would turn that into 18 quintillion nanoseconds at
    // the top of the report.
    static Site site{"NoUnderflow", __FILE__, __LINE__};
    const Counters before = Counters::of(site);
    Kaiwa::Metrics::record(site, 100, 500);
    EXPECT_EQ(Counters::of(site).since(before).self, 0u);
}

TEST(ProfilerTimer, NestedTimersAttributeTimeToTheInnerCall)
{
    static Site outer{"outer", __FILE__, __LINE__};
    static Site inner{"inner", __FILE__, __LINE__};
    const Counters outerBefore = Counters::of(outer);
    const Counters innerBefore = Counters::of(inner);
    {
        ScopedTimer outerTimer(outer);
        {
            ScopedTimer innerTimer(inner);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    const Counters outerDelta = Counters::of(outer).since(outerBefore);
    const Counters innerDelta = Counters::of(inner).since(innerBefore);

    ASSERT_EQ(outerDelta.calls, 1u);
    ASSERT_EQ(innerDelta.calls, 1u);
    // The inner call did the sleeping, so the outer frame's SELF time must be
    // a small fraction of its inclusive time.
    EXPECT_GT(innerDelta.self, 10'000'000u) << "the inner call should own the time it spent";
    EXPECT_LT(outerDelta.self, innerDelta.self / 2) << "the enclosing frame is being charged for its child's work";
    EXPECT_GE(outerDelta.inclusive, innerDelta.inclusive);
}

TEST(ProfilerTimer, SiblingTimersEachOwnTheirTime)
{
    static Site parent{"parent", __FILE__, __LINE__};
    static Site childA{"childA", __FILE__, __LINE__};
    static Site childB{"childB", __FILE__, __LINE__};
    const Counters before = Counters::of(parent);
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
    EXPECT_LT(Counters::of(parent).since(before).self, 10'000'000u) << "the parent kept one of its children's time";
}

/* ── Cost ──────────────────────────────────────────────────────────────── */

TEST(ProfilerTimer, PerCallOverheadStaysUnderTheStatedBound)
{
    // This is the test that makes "instrument every function" a defensible
    // plan. The bound is deliberately loose - it runs on shared CI hardware
    // and must not fail on noise - but it is orders of magnitude below the
    // string-copying, mutex-taking version this replaced, and it would catch
    // an allocation or a lock creeping back into the hot path.
    //
    // Measured as the BEST of several rounds after a warm-up, not as one
    // sample. One sample in the middle of the full suite read 556 ns against
    // this 500 ns bound while three fresh processes read 204-216 ns: the
    // cost had not changed, the machine had (repo review 2026-09-14, R06).
    // The minimum is the right statistic for an overhead claim - it is the
    // cost with the least interference - and the median is printed beside
    // it so a genuine regression cannot hide behind one lucky round either.
    static Site site{"overhead", __FILE__, __LINE__};
    constexpr int32_t kIterations = 200'000;
    constexpr int32_t kRounds = 5;

    const Counters before = Counters::of(site);

    auto round = []
    {
        const std::uint64_t started = nowNanos();
        for (int32_t i = 0; i < kIterations; ++i)
        {
            ScopedTimer timer(site);
        }
        return static_cast<double>(nowNanos() - started) / kIterations;
    };

    round(); // warm-up: page in the code and the site, prime the clock
    std::vector<double> samples;
    samples.reserve(kRounds);
    for (int32_t r = 0; r < kRounds; ++r)
    {
        samples.push_back(round());
    }
    std::sort(samples.begin(), samples.end());
    const double best = samples.front();
    const double median = samples[samples.size() / 2];

    std::printf("[profiler] %.1f ns per instrumented call (best of %d; median %.1f, worst %.1f)\n", best, kRounds,
                median, samples.back());
    EXPECT_LT(best, 500.0) << "the profiler is becoming the thing it measures: " << best << " ns per call";
    EXPECT_EQ(Counters::of(site).since(before).calls, static_cast<std::uint64_t>(kIterations) * (kRounds + 1));
}

TEST(ProfilerTimer, ThreadsDoNotSerialiseOnEachOther)
{
    // The old profiler funnelled every thread through one mutex, so it changed
    // the concurrency it was supposed to be observing. Four threads hammering
    // one site must all get their counts through.
    static Site site{"threaded", __FILE__, __LINE__};
    constexpr int32_t kPerThread = 20'000;
    constexpr int32_t kThreads = 4;
    const Counters before = Counters::of(site);

    std::vector<std::thread> workers;
    workers.reserve(kThreads);
    for (int32_t t = 0; t < kThreads; ++t)
    {
        workers.emplace_back(
            []
            {
                for (int32_t i = 0; i < kPerThread; ++i)
                {
                    ScopedTimer timer(site);
                }
            });
    }
    for (auto &worker : workers)
    {
        worker.join();
    }
    EXPECT_EQ(Counters::of(site).since(before).calls, static_cast<std::uint64_t>(kThreads) * kPerThread);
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
