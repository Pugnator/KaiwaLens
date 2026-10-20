/**
 * @file tst_screen_text_cache.cc
 * @brief The line store and the job queue of the screen text cache
 * (spec 067, T007).
 */

#include <gtest/gtest.h>

#include "screen_text/jobs.hh"
#include "screen_text/text_cache.hh"

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

using namespace Kaiwa::ScreenText;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace
{

CacheLine line(Rect bounds, const std::string &text = "x")
{
    CacheLine l;
    l.bounds = bounds;
    l.text = text;
    return l;
}

const Rect kMonitor{0, 0, 1920, 1080};

} // namespace

TEST(ScreenTextCache, OnlyCurrentLinesAnswerLookups)
{
    TextCache cache;
    cache.replace(kMonitor, {line({100, 100, 200, 30}, "a")});
    ASSERT_NE(cache.lineAt({150, 110}), nullptr);
    EXPECT_EQ(cache.lineAt({150, 110})->text, "a");
    EXPECT_EQ(cache.lineAt({10, 10}), nullptr);

    cache.markStale({140, 100, 32, 32});
    EXPECT_EQ(cache.lineAt({150, 110}), nullptr);
    EXPECT_TRUE(cache.linesIn({0, 0, 400, 400}).empty());
    EXPECT_TRUE(cache.anyStaleIn({0, 0, 400, 400}));
}

TEST(ScreenTextCache, AChangeOverlappingALineMakesItStaleUntilReplaced)
{
    TextCache cache;
    cache.replace(kMonitor, {line({100, 100, 200, 30}), line({100, 300, 200, 30})});
    EXPECT_EQ(cache.markStale({0, 90, 1920, 50}), 1);

    // Still stale after more frames without a read.
    EXPECT_EQ(cache.markStale({0, 0, 10, 10}), 0);
    EXPECT_EQ(cache.lineAt({150, 110}), nullptr);
    ASSERT_NE(cache.lineAt({150, 310}), nullptr); // the other line is untouched

    cache.replace({90, 90, 220, 50}, {line({100, 100, 200, 30}, "new")});
    ASSERT_NE(cache.lineAt({150, 110}), nullptr);
    EXPECT_EQ(cache.lineAt({150, 110})->text, "new");
}

TEST(ScreenTextCache, AReadReplacesEveryLineInsideTheJobRectangle)
{
    TextCache cache;
    cache.replace(kMonitor, {line({100, 100, 200, 30}, "stale-to-be"), line({100, 140, 200, 30}, "current"),
                             line({100, 500, 200, 30}, "outside")});
    cache.markStale({100, 100, 200, 30});

    cache.replace({90, 90, 220, 100}, {line({100, 120, 200, 30}, "fresh")});
    EXPECT_EQ(cache.size(), 2u);
    EXPECT_EQ(cache.lineAt({150, 130})->text, "fresh");
    EXPECT_EQ(cache.lineAt({150, 510})->text, "outside");
}

TEST(ScreenTextCache, ALineCutByTheJobRectangleIsKept)
{
    TextCache cache;
    cache.replace(kMonitor, {line({100, 100, 200, 30}, "cut")});
    cache.replace({100, 100, 100, 30}, {}); // the line sticks out of the rectangle
    EXPECT_EQ(cache.size(), 1u);
}

TEST(ScreenTextCache, AMovedBlockTranslatesTheLinesWhollyInsideIt)
{
    TextCache cache;
    cache.replace(kMonitor, {line({100, 200, 200, 30}, "inside"), line({100, 500, 200, 30}, "outside")});
    EXPECT_EQ(cache.translate({0, 150, 1920, 200}, 0, -100), 1);
    ASSERT_NE(cache.lineAt({150, 110}), nullptr);
    EXPECT_EQ(cache.lineAt({150, 110})->text, "inside");
    EXPECT_EQ(cache.lineAt({150, 210}), nullptr);
}

TEST(ScreenTextCache, ARegionGoingBlankLeavesNoAnswerableLine)
{
    TextCache cache;
    cache.replace(kMonitor, {line({100, 100, 200, 30})});
    cache.markStale({0, 0, 1920, 1080});
    cache.replace({0, 0, 1920, 1080}, {}); // the read found nothing
    EXPECT_EQ(cache.size(), 0u);
    EXPECT_EQ(cache.lineAt({150, 110}), nullptr);
}

TEST(ScreenTextCache, JobsCloserThanALineHeightMerge)
{
    JobQueue queue;
    TextCache cache;
    const auto now = Clock::now();
    queue.addDamage({{100, 100, 32, 32}, {140, 100, 32, 32}}, cache, kMonitor, now, 100ms);
    EXPECT_EQ(queue.waiting(), 1u);

    queue.addDamage({{900, 800, 32, 32}}, cache, kMonitor, now, 100ms);
    EXPECT_EQ(queue.waiting(), 2u);
}

TEST(ScreenTextCache, AJobGrowsToTheWholeLinesItTouches)
{
    JobQueue queue;
    TextCache cache;
    cache.replace(kMonitor, {line({100, 100, 800, 30}, "a long line")});
    queue.addDamage({{500, 100, 32, 32}}, cache, kMonitor, Clock::now(), 100ms);
    ASSERT_EQ(queue.jobs().size(), 1u);
    const Rect job = queue.jobs()[0].rect;
    EXPECT_LE(job.x, 100);
    EXPECT_GE(right(job), 900);
}

TEST(ScreenTextCache, ALookupJobIsTakenFirstThenTheNearestToThePointer)
{
    JobQueue queue;
    const auto t0 = Clock::now();
    queue.add({1500, 900, 100, 40}, JobReason::Damage, t0);
    queue.add({100, 100, 100, 40}, JobReason::Damage, t0);
    queue.add({1000, 500, 100, 40}, JobReason::Lookup, t0);

    const Point pointer{110, 110};
    const auto now = t0 + 1s;
    auto first = queue.take(pointer, now, 1);
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->reason, JobReason::Lookup);

    auto second = queue.take(pointer, now, 1);
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->rect.x, 100); // nearest the pointer

    auto third = queue.take(pointer, now, 1);
    ASSERT_TRUE(third.has_value());
    EXPECT_EQ(third->rect.x, 1500);
    EXPECT_FALSE(queue.take(pointer, now, 1).has_value());
}

TEST(ScreenTextCache, AJobIsNotTakenBeforeItsTilesHaveSettled)
{
    JobQueue queue;
    const auto t0 = Clock::now();
    queue.add({100, 100, 100, 40}, JobReason::Damage, t0 + 200ms);
    EXPECT_FALSE(queue.take({0, 0}, t0 + 100ms, 1).has_value());
    EXPECT_TRUE(queue.take({0, 0}, t0 + 300ms, 1).has_value());
}

TEST(ScreenTextCache, ATileChangingMidReadDropsTheJobAndMakesANewOne)
{
    JobQueue queue;
    const auto t0 = Clock::now();
    const uint64_t id = queue.add({100, 100, 100, 40}, JobReason::Damage, t0);
    auto job = queue.take({0, 0}, t0, 5);
    ASSERT_TRUE(job.has_value());
    EXPECT_EQ(job->id, id);

    EXPECT_EQ(queue.noteChange({120, 110, 32, 32}, t0 + 50ms, 100ms), 1);
    EXPECT_FALSE(queue.finish(id)); // its result is discarded
    EXPECT_EQ(queue.waiting(), 1u); // and the area is read again
}

TEST(ScreenTextCache, AFinishedJobKeepsItsResult)
{
    JobQueue queue;
    const auto t0 = Clock::now();
    const uint64_t id = queue.add({100, 100, 100, 40}, JobReason::Damage, t0);
    queue.take({0, 0}, t0, 1);
    EXPECT_EQ(queue.noteChange({1000, 800, 32, 32}, t0, 100ms), 0); // elsewhere
    EXPECT_TRUE(queue.finish(id));
}

TEST(ScreenTextCache, ABoxTouchingANonMonitorEdgeGrowsTheJobOnce)
{
    JobQueue queue;
    const auto t0 = Clock::now();
    const uint64_t id = queue.add({100, 100, 400, 40}, JobReason::Damage, t0);
    queue.take({0, 0}, t0, 1);

    // The line runs to the job's right edge: it goes on.
    const auto grown = queue.regrow(id, {120, 105, 380, 30}, kMonitor);
    ASSERT_TRUE(grown.has_value());
    EXPECT_GT(right(*grown), 500);

    // Once only.
    EXPECT_FALSE(queue.regrow(id, {120, 105, 380, 30}, kMonitor).has_value());
}

TEST(ScreenTextCache, ABoxTouchingTheMonitorEdgeDoesNotGrowTheJob)
{
    JobQueue queue;
    const auto t0 = Clock::now();
    const Rect job{1520, 100, 400, 40}; // its right edge is the monitor's
    const uint64_t id = queue.add(job, JobReason::Damage, t0);
    queue.take({0, 0}, t0, 1);
    EXPECT_FALSE(queue.regrow(id, {1600, 105, 320, 30}, kMonitor).has_value());
}
