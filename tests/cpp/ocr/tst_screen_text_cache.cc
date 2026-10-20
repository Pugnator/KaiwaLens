/**
 * @file tst_screen_text_cache.cc
 * @brief The line store and the job queue of the screen text cache
 * (spec 067, T007).
 */

#include <gtest/gtest.h>

#include "ocr/ocr_engine.hh"
#include "screen_text/jobs.hh"
#include "screen_text/lookup_gesture.hh"
#include "screen_text/session_core.hh"
#include "screen_text/text_cache.hh"

#include <chrono>
#include <cstdint>
#include <optional>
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

// ---- The session core: frames in, reads out, results back (T016) ----

namespace
{

using Kaiwa::Platform::ScreenStream::Frame;

Frame frameOf(int32_t w, int32_t h, uint64_t sequence, std::optional<std::vector<Rect>> damage = std::nullopt,
              uint8_t shade = 0)
{
    Frame f;
    f.image.width = w;
    f.image.height = h;
    f.image.stride = w * 4;
    f.image.scale = 1.0f;
    f.image.pixels.assign(static_cast<std::size_t>(f.image.stride) * static_cast<std::size_t>(h), shade);
    f.sequence = sequence;
    f.damage = std::move(damage);
    return f;
}

/// Reads and finishes every job that is due, with one line each.
void drain(SessionCore &core, Point pointer, Clock::time_point now, int32_t &reads)
{
    while (auto read = core.nextRead(pointer, now))
    {
        ++reads;
        CacheLine l;
        l.bounds = {read->crop.originX + 5, read->crop.originY + 5, 60, 20};
        l.text = "x";
        core.onResult(read->jobId, {l}, {}, now);
    }
}

} // namespace

TEST(ScreenTextSession, TheFirstFrameReadsTheWholeMonitorNearestThePointerFirst)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 800, 1), t0);

    auto first = core.nextRead({100, 700}, t0);
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->reason, JobReason::MonitorEntered);
    EXPECT_GE(first->crop.originY + first->crop.height, 700); // the band holding the pointer

    int32_t reads = 1;
    core.onResult(first->jobId, {}, {}, t0);
    drain(core, {100, 700}, t0, reads);
    EXPECT_GE(reads, 3); // 800 high, in bands
}

TEST(ScreenTextSession, AStillScreenQueuesNothing)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 480, 1), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0, reads);

    core.onFrame(frameOf(640, 480, 2, std::vector<Rect>{{0, 0, 640, 480}}), t0 + 100ms); // over-reported
    EXPECT_FALSE(core.nextRead({0, 0}, t0 + 1s).has_value());
}

TEST(ScreenTextSession, AChangeIsReadOnceItHasSettledAndReplacesTheStaleLine)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 480, 1), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0, reads);
    ASSERT_NE(core.cache().lineAt({10, 10}), nullptr);

    core.onFrame(frameOf(640, 480, 2, std::nullopt, 7), t0 + 200ms); // everything changes
    EXPECT_EQ(core.cache().lineAt({10, 10}), nullptr);               // stale at once
    EXPECT_FALSE(core.nextRead({0, 0}, t0 + 250ms).has_value());     // not settled yet

    reads = 0;
    drain(core, {0, 0}, t0 + 400ms, reads);
    EXPECT_GE(reads, 1);
    EXPECT_NE(core.cache().lineAt({10, 10}), nullptr);
}

TEST(ScreenTextSession, ATileChangingMidReadDropsTheResultAndReadsAgain)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 270, 1), t0);
    auto read = core.nextRead({0, 0}, t0);
    ASSERT_TRUE(read.has_value());

    core.onFrame(frameOf(640, 270, 2, std::nullopt, 9), t0 + 50ms);
    CacheLine l;
    l.bounds = {10, 10, 50, 20};
    EXPECT_FALSE(core.onResult(read->jobId, {l}, {}, t0 + 60ms));
    EXPECT_EQ(core.cache().size(), 0u);
    EXPECT_TRUE(core.nextRead({0, 0}, t0 + 500ms).has_value()); // the area is read again
}

TEST(ScreenTextSession, ABlockThatMovedKeepsItsLinesWithoutAReadingThemAgain)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 270, 1), t0);
    auto read = core.nextRead({0, 0}, t0);
    ASSERT_TRUE(read.has_value());
    CacheLine l;
    l.bounds = {32, 128, 64, 32};
    l.text = "moved";
    core.onResult(read->jobId, {l}, {}, t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0, reads);

    // The screen scrolled up by 64: the block at y 128..192 now sits at 64..128.
    Frame f = frameOf(640, 270, 2, std::vector<Rect>{{0, 0, 640, 270}}, 3);
    f.moves.push_back({Rect{0, 128, 640, 100}, 0, -64});
    core.onFrame(std::move(f), t0 + 200ms);
    ASSERT_NE(core.cache().lineAt({40, 70}), nullptr);
    EXPECT_EQ(core.cache().lineAt({40, 70})->text, "moved");
}

TEST(ScreenTextSession, ALookupOnUnreadTextIsReadBeforeAnythingElse)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 800, 1), t0);
    core.lookupAt({300, 700}, t0);
    auto first = core.nextRead({0, 0}, t0);
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->reason, JobReason::Lookup);
}

TEST(ScreenTextSession, ResultsAreMappedToDesktopUnitsAndLowConfidenceIsDropped)
{
    std::vector<Kaiwa::OCR::OCRTextResult> items(2);
    items[0].text = "keep";
    items[0].confidence = 0.9f;
    items[0].polygon = {{20, 10}, {120, 10}, {120, 50}, {20, 50}};
    items[1].text = "drop";
    items[1].confidence = 0.1f;
    items[1].polygon = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};

    // A crop that starts at (1000, 500) read at twice the desktop scale.
    const auto lines = SessionCore::linesFrom(items, 1000, 500, 2.0, Clock::now());
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].bounds.x, 1010);
    EXPECT_EQ(lines[0].bounds.y, 505);
    EXPECT_EQ(lines[0].bounds.width, 50);
    EXPECT_EQ(lines[0].bounds.height, 20);
}

// ---- Which character is under the pointer, and when the held key fires (T024, T025) ----

TEST(ScreenTextLookup, ThePointerMapsToTheCharacterWhoseSpanHoldsIt)
{
    CacheLine l;
    l.bounds = {100, 100, 300, 30};
    l.text = "あいう"; // three bytes each
    l.spans = {{0, 0.0f, 0.2f}, {3, 0.2f, 0.7f}, {6, 0.7f, 1.0f}};
    EXPECT_EQ(byteOffsetAt(l, {110, 110}), 0u); // 10 / 300: the first fifth
    EXPECT_EQ(byteOffsetAt(l, {200, 110}), 3u); // a third in
    EXPECT_EQ(byteOffsetAt(l, {390, 110}), 6u);
    EXPECT_FALSE(byteOffsetAt(l, {50, 110}).has_value());
    EXPECT_FALSE(byteOffsetAt(l, {200, 500}).has_value());
}

TEST(ScreenTextLookup, ALineWithoutSpansIsSplitEvenlyByCharacter)
{
    CacheLine l;
    l.bounds = {0, 0, 300, 30};
    l.text = "あいう";
    EXPECT_EQ(byteOffsetAt(l, {10, 10}), 0u);
    EXPECT_EQ(byteOffsetAt(l, {150, 10}), 3u);
    EXPECT_EQ(byteOffsetAt(l, {290, 10}), 6u);
}

TEST(ScreenTextLookup, AVerticalLineRunsTopToBottom)
{
    CacheLine l;
    l.bounds = {50, 0, 30, 300};
    l.vertical = true;
    l.text = "あいう";
    l.spans = {{0, 0.0f, 0.5f}, {3, 0.5f, 0.8f}, {6, 0.8f, 1.0f}};
    EXPECT_EQ(byteOffsetAt(l, {60, 10}), 0u);
    EXPECT_EQ(byteOffsetAt(l, {60, 200}), 3u);
    EXPECT_EQ(byteOffsetAt(l, {60, 290}), 6u);
}

TEST(ScreenTextLookup, TheKeyFiresOnceAfterThePointerHasRested)
{
    LookupGesture g;
    const auto t0 = Clock::now();
    const LookupGesture::Target here{1, 3};
    EXPECT_FALSE(g.update(true, here, t0));
    EXPECT_FALSE(g.update(true, here, t0 + 100ms));
    EXPECT_TRUE(g.update(true, here, t0 + 160ms));
    EXPECT_FALSE(g.update(true, here, t0 + 400ms)); // once per rest
}

TEST(ScreenTextLookup, CrossingTextDoesNotFireAndAnotherCharacterArmsItAgain)
{
    LookupGesture g;
    const auto t0 = Clock::now();
    EXPECT_FALSE(g.update(true, LookupGesture::Target{1, 0}, t0));
    EXPECT_FALSE(g.update(true, LookupGesture::Target{1, 3}, t0 + 100ms)); // moved on before resting
    EXPECT_FALSE(g.update(true, LookupGesture::Target{1, 6}, t0 + 200ms));
    EXPECT_FALSE(g.update(true, LookupGesture::Target{1, 6}, t0 + 300ms));
    EXPECT_TRUE(g.update(true, LookupGesture::Target{1, 6}, t0 + 360ms));
}

TEST(ScreenTextLookup, ReleasingTheKeyOrLeavingTheTextResets)
{
    LookupGesture g;
    const auto t0 = Clock::now();
    const LookupGesture::Target here{1, 3};
    g.update(true, here, t0);
    EXPECT_TRUE(g.update(true, here, t0 + 200ms));
    EXPECT_FALSE(g.update(false, here, t0 + 250ms)); // the key let go
    EXPECT_FALSE(g.update(true, here, t0 + 300ms));  // pressed again: the rest starts over
    EXPECT_TRUE(g.update(true, here, t0 + 460ms));

    EXPECT_FALSE(g.update(true, std::nullopt, t0 + 500ms)); // off the text
    EXPECT_FALSE(g.update(true, here, t0 + 520ms));
}

TEST(ScreenTextLookup, WithTheKeyUpNothingEverFires)
{
    LookupGesture g;
    const auto t0 = Clock::now();
    for (int32_t i = 0; i < 20; ++i)
    {
        EXPECT_FALSE(g.update(false, LookupGesture::Target{1, 3}, t0 + std::chrono::milliseconds(i * 50)));
    }
}

// ---- A capture answered from the cache (T026) ----

TEST(ScreenTextCapture, IsAnsweredOnlyWhenEveryPartOfTheAreaHasBeenRead)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 270, 1), t0);
    const Rect area{10, 10, 300, 100};
    EXPECT_FALSE(core.canAnswer(area)); // nothing read yet

    int32_t reads = 0;
    drain(core, {0, 0}, t0, reads); // the read finds one line near the corner
    EXPECT_TRUE(core.canAnswer(area));
}

TEST(ScreenTextCapture, IsNotAnsweredOverStaleOrUnreadTextOrOffTheMonitor)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 270, 1), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0, reads);
    const Rect area{10, 10, 300, 100};
    ASSERT_TRUE(core.canAnswer(area));

    core.onFrame(frameOf(640, 270, 2, std::nullopt, 5), t0 + 200ms); // the page changed
    EXPECT_FALSE(core.canAnswer(area));                              // stale, and a read is waiting
    EXPECT_FALSE(core.canAnswer({600, 10, 300, 100}));               // sticks out of the monitor
}

TEST(ScreenTextCapture, NeedsSomeTextToAnswerWith)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 270, 1), t0);
    while (auto read = core.nextRead({0, 0}, t0))
    {
        core.onResult(read->jobId, {}, {}, t0); // everything read, nothing found
    }
    EXPECT_FALSE(core.canAnswer({10, 10, 300, 100})); // a capture reads the screen itself
}
