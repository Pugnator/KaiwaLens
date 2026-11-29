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

#include <tinylog/sink.hpp>
#include <tinylog/tinylog.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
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

TEST(ScreenTextCache, ALineReadAgainUnchangedKeepsItsId)
{
    // A pointer resting on it, and the lens's description of it, outlast the
    // read (spec 068 US3; the Mac trial, 2026-10-21).
    TextCache cache;
    cache.replace(kMonitor, {line({100, 100, 200, 30}, "a"), line({100, 200, 200, 30}, "b")});
    const uint64_t a = cache.lineAt({150, 110})->id;
    const uint64_t b = cache.lineAt({150, 210})->id;
    cache.markStale({0, 90, 1920, 200});
    EXPECT_TRUE(cache.staleAt({150, 110}));
    cache.replace({0, 90, 1920, 200}, {line({101, 99, 200, 31}, "a"), line({100, 200, 200, 30}, "c")});
    EXPECT_FALSE(cache.staleAt({150, 110}));
    ASSERT_NE(cache.lineAt({150, 110}), nullptr);
    EXPECT_EQ(cache.lineAt({150, 110})->id, a); // same text, a pixel off: the same line
    ASSERT_NE(cache.lineAt({150, 210}), nullptr);
    EXPECT_NE(cache.lineAt({150, 210})->id, b); // other text: a new line
    EXPECT_NE(cache.lineAt({150, 210})->id, a);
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

TEST(ScreenTextCache, ABoxTouchingANonMonitorEdgeIsFollowedUntilTheLineEnds)
{
    JobQueue queue;
    const auto t0 = Clock::now();
    const uint64_t id = queue.add({100, 100, 400, 40}, JobReason::Damage, t0);
    queue.take({0, 0}, t0, 1);

    // The line runs to the job's right edge: it goes on, read again with that
    // side grown by the line's own length.
    const auto grown = queue.regrow(id, {120, 105, 380, 30}, kMonitor);
    ASSERT_TRUE(grown.has_value());
    EXPECT_GE(right(*grown), 500 + 380);

    // One new read per read; the new one may grow again, kMaxGrows reads in all.
    EXPECT_FALSE(queue.regrow(id, {120, 105, 380, 30}, kMonitor).has_value());
    uint64_t last = queue.jobs().back().id;
    int32_t grows = 1;
    while (true)
    {
        queue.take({0, 0}, t0, last);
        const Rect r = queue.find(last)->rect;
        if (!queue.regrow(last, {r.x + 10, r.y + 5, r.width - 10, 30}, kMonitor).has_value())
        {
            break;
        }
        last = queue.jobs().back().id;
        ++grows;
    }
    EXPECT_LE(grows, kMaxGrows);
}

TEST(ScreenTextCache, AColumnCutByABandIsReadAgainAsFarAsItGoes)
{
    // A vertical line cut by the bottom of a band: the band is read again
    // grown below by the column's own length, not by one line height.
    JobQueue queue;
    const auto t0 = Clock::now();
    const uint64_t id = queue.add({0, 0, 1920, 300}, JobReason::MonitorEntered, t0);
    queue.take({0, 0}, t0, 1);
    const auto grown = queue.regrow(id, {400, 130, 28, 170}, kMonitor);
    ASSERT_TRUE(grown.has_value());
    EXPECT_GE(bottom(*grown), 300 + 170);
}

TEST(ScreenTextCache, AWholeLineReadReplacesThePieceOfItAnotherReadKept)
{
    // Two reads met the same column: one kept its top half, the other read it
    // whole. Only the whole one is left, whichever came last.
    TextCache cache;
    cache.replace({0, 0, 1920, 300}, {line({400, 130, 28, 170}, "top")});
    // The second read's rectangle starts below the piece's top, so the piece
    // is not inside it: only being a piece of the whole line removes it.
    cache.replace({0, 150, 1920, 400}, {line({400, 128, 29, 263}, "whole")});
    ASSERT_EQ(cache.size(), 1u);
    EXPECT_EQ(cache.all()[0].text, "whole");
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
    items[0].text = "読む";
    items[0].confidence = 0.9f;
    items[0].polygon = {{20, 10}, {120, 10}, {120, 50}, {20, 50}};
    items[1].text = "書く";
    items[1].confidence = 0.1f;
    items[1].polygon = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};

    // A crop that starts at (1000, 500) read at twice the desktop scale.
    const auto lines = SessionCore::linesFrom(items, 1000, 500, 2.0, Clock::now());
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].text, "読む");
    EXPECT_EQ(lines[0].bounds.x, 1010);
    EXPECT_EQ(lines[0].bounds.y, 505);
    EXPECT_EQ(lines[0].bounds.width, 50);
    EXPECT_EQ(lines[0].bounds.height, 20);
}

// T068 (FR-011): the cache keeps what a capture of the same place shows,
// through the one rule both ask (PopupText::judgeLines). Before, it kept a
// line of English and the page's printed furigana, and a held key over them
// answered with a card a capture would never have offered.
TEST(ScreenTextSession, KeepsOnlyTheLinesACaptureWouldShow)
{
    std::vector<Kaiwa::OCR::OCRTextResult> items(3);
    items[0].text = "研修"; // the line, 50 high
    items[0].confidence = 0.9f;
    items[0].polygon = {{0, 40}, {200, 40}, {200, 90}, {0, 90}};
    items[1].text = "けんしゅう"; // its printed reading, small, just above and over it
    items[1].confidence = 0.9f;
    items[1].polygon = {{60, 12}, {140, 12}, {140, 32}, {60, 32}};
    items[2].text = "Settings"; // a button's English label beside it
    items[2].confidence = 0.95f;
    items[2].polygon = {{300, 40}, {400, 40}, {400, 70}, {300, 70}};

    const auto hidden = SessionCore::linesFrom(items, 0, 0, 1.0, Clock::now(), /*hidePrintedFurigana=*/true);
    ASSERT_EQ(hidden.size(), 1u);
    EXPECT_EQ(hidden[0].text, "研修");

    // The learner who asked to see the page's furigana gets them, not the English.
    const auto shown = SessionCore::linesFrom(items, 0, 0, 1.0, Clock::now(), /*hidePrintedFurigana=*/false);
    ASSERT_EQ(shown.size(), 2u);
    EXPECT_EQ(shown[0].text, "研修");
    EXPECT_EQ(shown[1].text, "けんしゅう");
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

// ---- A playing video through the session core (T037) ----

namespace
{

/// A 640x360 monitor with a picture at (64,64) 320x160 that changes every
/// frame and a caption at (128,160) 128x32 that holds still.
Frame videoFrame(uint64_t sequence, uint8_t picture, uint8_t caption)
{
    Frame f = frameOf(640, 360, sequence);
    auto paint = [&](int32_t x0, int32_t y0, int32_t w, int32_t h, uint8_t v)
    {
        for (int32_t y = y0; y < y0 + h; ++y)
        {
            for (int32_t x = x0; x < x0 + w; ++x)
            {
                f.image.pixels[static_cast<std::size_t>(y) * f.image.stride + static_cast<std::size_t>(x) * 4] = v;
            }
        }
    };
    paint(64, 64, 320, 160, picture);
    paint(128, 160, 128, 32, caption);
    return f;
}

} // namespace

TEST(ScreenTextVideo, AMovingPictureIsNotReadButItsStillCaptionIs)
{
    // The caption reading decision 004 tried, still measured by the replay bench.
    SessionCore core(100ms);
    core.readCaptionsOverVideo(true);
    const auto t0 = Clock::now();
    core.onFrame(videoFrame(1, 10, 200), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0 + 50ms, reads);

    bool sawOverlay = false;
    for (int32_t i = 1; i <= 20; ++i)
    {
        const auto now = t0 + std::chrono::milliseconds(100 * i);
        core.onFrame(videoFrame(static_cast<uint64_t>(i + 1), static_cast<uint8_t>(10 + i * 9), 200), now);
        while (auto read = core.nextRead({0, 0}, now))
        {
            sawOverlay = sawOverlay || read->reason == JobReason::Overlay;
            // Nothing may be read from inside the picture itself.
            if (read->reason == JobReason::Damage)
            {
                EXPECT_FALSE(contains(Rect{64, 64, 320, 160}, Rect{read->crop.originX, read->crop.originY,
                                                                   read->crop.width, read->crop.height}));
            }
            CacheLine l;
            l.bounds = {read->crop.originX + 5, read->crop.originY + 5, 40, 20};
            l.text = "caption";
            core.onResult(read->jobId, {l}, {}, now);
        }
    }
    EXPECT_FALSE(core.movingAreas().areas().empty());
    EXPECT_TRUE(sawOverlay);
}

TEST(ScreenTextVideo, ALineReadFromAnOverlayJobIsKeptAsAnOverlay)
{
    // The caption reading decision 004 tried, still measured by the replay bench.
    SessionCore core(100ms);
    core.readCaptionsOverVideo(true);
    const auto t0 = Clock::now();
    core.onFrame(videoFrame(1, 10, 200), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0 + 50ms, reads);
    for (int32_t i = 1; i <= 20; ++i)
    {
        const auto now = t0 + std::chrono::milliseconds(100 * i);
        core.onFrame(videoFrame(static_cast<uint64_t>(i + 1), static_cast<uint8_t>(10 + i * 9), 200), now);
        while (auto read = core.nextRead({0, 0}, now))
        {
            CacheLine l;
            l.bounds = {140, 165, 100, 20};
            l.text = "caption";
            core.onResult(read->jobId, {l}, {}, now);
        }
    }
    const CacheLine *caption = core.cache().lineAt({150, 170});
    ASSERT_NE(caption, nullptr);
    EXPECT_EQ(caption->source, LineSource::Overlay);
}

TEST(ScreenTextVideo, NothingInOrBesideAPlayingPictureIsReadButTextElsewhereIs)
{
    // As the app runs it: captions are Watch's. A picture at (64,64) 320x160
    // changes every frame; its controls bar (64,192 320x32) every fourth; a
    // strip half on its right edge (384,64 32x160) every third; a word far
    // away (512,300) once. Only the word may be read once the picture is known.
    const Rect picture{64, 64, 320, 160};
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    auto frame = [&](int32_t i)
    {
        Frame f = frameOf(640, 360, static_cast<uint64_t>(i + 1));
        auto paint = [&](int32_t x0, int32_t y0, int32_t w, int32_t h, uint8_t v)
        {
            for (int32_t y = y0; y < y0 + h; ++y)
            {
                for (int32_t x = x0; x < x0 + w; ++x)
                {
                    f.image.pixels[static_cast<std::size_t>(y) * f.image.stride + static_cast<std::size_t>(x) * 4] = v;
                }
            }
        };
        paint(64, 64, 320, 160, static_cast<uint8_t>(10 + i * 9));
        paint(64, 192, 320, 32, static_cast<uint8_t>(40 + (i / 4) * 7));
        paint(384, 64, 32, 160, static_cast<uint8_t>(90 + (i / 3) * 5));
        paint(512, 300, 64, 32, i >= 25 ? 250 : 0);
        return f;
    };
    core.onFrame(frame(0), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0 + 50ms, reads);
    int32_t besidePicture = 0;
    bool wordRead = false;
    for (int32_t i = 1; i <= 40; ++i)
    {
        const auto now = t0 + std::chrono::milliseconds(100 * i);
        core.onFrame(frame(i), now);
        while (auto read = core.nextRead({0, 0}, now))
        {
            const Rect crop{read->crop.originX, read->crop.originY, read->crop.width, read->crop.height};
            if (i > 12 && intersects(grow(picture, kTile), crop))
            {
                ++besidePicture;
            }
            wordRead = wordRead || intersects(crop, Rect{512, 300, 64, 32});
            core.onResult(read->jobId, {}, {}, now);
        }
    }
    ASSERT_FALSE(core.movingAreas().areas().empty());
    EXPECT_EQ(besidePicture, 0);
    EXPECT_TRUE(wordRead);
}

TEST(ScreenTextVideo, APausedPictureIsReadWholeOnceItStops)
{
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(videoFrame(1, 10, 200), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0 + 50ms, reads);
    for (int32_t i = 1; i <= 14; ++i)
    {
        core.onFrame(videoFrame(static_cast<uint64_t>(i + 1), static_cast<uint8_t>(10 + i * 9), 200),
                     t0 + std::chrono::milliseconds(100 * i));
    }
    ASSERT_FALSE(core.movingAreas().areas().empty());
    // Drain what was queued, then let the clock run with no frames at all.
    auto last = t0 + 1500ms;
    while (core.nextRead({0, 0}, last).has_value())
    {
    }
    core.tick(t0 + 4500ms);
    EXPECT_TRUE(core.movingAreas().areas().empty());
    EXPECT_TRUE(core.nextRead({0, 0}, t0 + 5000ms).has_value()); // read whole once
}

// ---- The log never carries what was read (T065, FR-017, research R12) ----

namespace
{
/// Every record logged while armed, for the test below. A sink stays in the
/// logger once added, so it is added once and armed only while it is wanted.
struct LogCatch
{
    std::mutex mutex;
    std::vector<std::string> messages;
    std::atomic<bool> armed{false};
};
LogCatch &logCatch()
{
    static LogCatch *const c = []
    {
        auto *catcher = new LogCatch();
        tinylog::add_sink(std::make_shared<tinylog::CallbackSink>(
            [catcher](const tinylog::Record &record)
            {
                if (catcher->armed.load(std::memory_order_acquire))
                {
                    std::lock_guard<std::mutex> lock(catcher->mutex);
                    catcher->messages.emplace_back(record.message);
                }
            }));
        return catcher;
    }();
    return *c;
}
} // namespace

TEST(ScreenTextSession, TheLogCarriesNoTextThatWasRead)
{
    // A page whose every line says the marker, read, changed, looked up and
    // counted: the log may say where and how long, never what (FR-017).
    const std::string marker = "\xE7\xA7\x98\xE5\xAF\x86\xE3\x81\xAE\xE5\x8D\xB0ZQX"; // 秘密の印ZQX
    LogCatch &c = logCatch();
    {
        std::lock_guard<std::mutex> lock(c.mutex);
        c.messages.clear();
    }
    c.armed.store(true, std::memory_order_release);

    SessionCore core(0ms);
    const auto t0 = Clock::now();
    core.onFrame(frameOf(640, 400, 1), t0);
    int32_t reads = 0;
    while (auto read = core.nextRead({100, 100}, t0))
    {
        ++reads;
        std::vector<Kaiwa::OCR::OCRTextResult> items(1);
        items[0].text = marker;
        items[0].display_text = marker;
        items[0].confidence = 0.9f;
        items[0].polygon = {{10, 10}, {300, 10}, {300, 40}, {10, 40}};
        auto lines = SessionCore::linesFrom(items, read->crop.originX, read->crop.originY, 1.0, t0);
        ReadStats stats;
        stats.readMs = 12.0;
        core.onResult(read->jobId, std::move(lines), stats, t0);
    }
    ASSERT_GT(reads, 0);
    ASSERT_NE(core.cache().lineAt({50, 20}), nullptr); // the marker was kept

    // The page changes under a line, is read again, and a lookup asks there.
    core.onFrame(frameOf(640, 400, 2, std::vector<Rect>{{0, 0, 640, 60}}, 7), t0 + 10ms);
    core.lookupAt({50, 20}, t0 + 10ms);
    while (auto read = core.nextRead({50, 20}, t0 + 50ms))
    {
        std::vector<Kaiwa::OCR::OCRTextResult> items(1);
        items[0].text = marker;
        items[0].confidence = 0.9f;
        items[0].polygon = {{10, 10}, {300, 10}, {300, 40}, {10, 40}};
        core.onResult(read->jobId, SessionCore::linesFrom(items, read->crop.originX, read->crop.originY, 1.0, t0), {},
                      t0 + 60ms);
    }
    (void)core.takeCounters();
    tinylog::flush();
    c.armed.store(false, std::memory_order_release);

    std::lock_guard<std::mutex> lock(c.mutex);
    EXPECT_FALSE(c.messages.empty()); // the reads were logged, so the check means something
    for (const std::string &message : c.messages)
    {
        EXPECT_EQ(message.find(marker), std::string::npos) << message;
        EXPECT_EQ(message.find("ZQX"), std::string::npos) << message;
    }
}
// ---- Watch's band (T066, FR-021) ----

namespace
{
/// A monitor read once, every band of it holding a line "x" (drain), then
/// Watch drawn over its lower quarter with one subtitle of its own.
SessionCore withWatchBand(Clock::time_point t0)
{
    SessionCore core(0ms);
    core.onFrame(frameOf(640, 400, 1), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0, reads);
    CacheLine subtitle;
    subtitle.bounds = {50, 320, 200, 30};
    subtitle.text = "\xE5\xAD\x97\xE5\xB9\x95"; // 字幕
    core.setWatchBand(Rect{0, 300, 640, 100}, {subtitle});
    return core;
}
} // namespace

TEST(ScreenTextWatchBand, ALookupInsideTheBandAnswersFromWatchsLines)
{
    const auto t0 = Clock::now();
    SessionCore core = withWatchBand(t0);
    const CacheLine *inBand = core.answerLineAt({60, 330});
    ASSERT_NE(inBand, nullptr);
    EXPECT_EQ(inBand->text, "\xE5\xAD\x97\xE5\xB9\x95");
    EXPECT_EQ(inBand->source, LineSource::Watch);
    EXPECT_EQ(core.answerLineAt({500, 380}), nullptr); // in the band, where Watch has no line
    // What the cache had read in the band is gone: Watch answers there now.
    for (const CacheLine &line : core.cache().all())
    {
        EXPECT_FALSE(intersects(Rect{0, 300, 640, 100}, line.bounds));
    }
    // Outside the band, the cache answers as before.
    const CacheLine *outside = core.answerLineAt({10, 10});
    ASSERT_NE(outside, nullptr);
    EXPECT_EQ(outside->text, "x");
}

TEST(ScreenTextWatchBand, TheBandIsNotReadAndACaptureOfItReadsTheScreen)
{
    const auto t0 = Clock::now();
    SessionCore core = withWatchBand(t0);
    // A change inside the band (the subtitle changing) is Watch's: no read.
    core.onFrame(frameOf(640, 400, 2, std::vector<Rect>{{0, 300, 640, 100}}, 9), t0 + 10ms);
    EXPECT_FALSE(core.nextRead({60, 330}, t0 + 200ms).has_value());
    // Nor does a lookup there ask for one.
    core.lookupAt({500, 380}, t0 + 200ms);
    EXPECT_FALSE(core.nextRead({500, 380}, t0 + 300ms).has_value());
    // A capture touching the band reads the screen itself; one beside it is answered.
    EXPECT_FALSE(core.canAnswer({0, 280, 200, 60}));
    EXPECT_TRUE(core.canAnswer({0, 0, 120, 40}));
}

TEST(ScreenTextWatchBand, WatchStoppingGivesTheBandBackToTheCache)
{
    const auto t0 = Clock::now();
    SessionCore core = withWatchBand(t0);
    core.setWatchBand(std::nullopt, {});
    EXPECT_FALSE(core.watchBand().has_value());
    EXPECT_EQ(core.answerLineAt({60, 330}), nullptr); // Watch's subtitle no longer answers
    core.onFrame(frameOf(640, 400, 2, std::vector<Rect>{{0, 300, 640, 100}}, 9), t0 + 10ms);
    EXPECT_TRUE(core.nextRead({60, 330}, t0 + 200ms).has_value()); // the cache reads it again
}
TEST(ScreenTextVideo, ByDefaultNothingOverAPlayingVideoIsRead)
{
    // The owner's decision (log 013): subtitles on a playing video are Watch's.
    // The picture is found and left alone, captions over it included.
    SessionCore core(100ms);
    const auto t0 = Clock::now();
    core.onFrame(videoFrame(1, 10, 200), t0);
    int32_t reads = 0;
    drain(core, {0, 0}, t0 + 50ms, reads);
    int32_t afterwards = 0;
    for (int32_t i = 1; i <= 20; ++i)
    {
        const auto now = t0 + std::chrono::milliseconds(100 * i);
        core.onFrame(videoFrame(static_cast<uint64_t>(i + 1), static_cast<uint8_t>(10 + i * 9), 200), now);
        while (auto read = core.nextRead({0, 0}, now))
        {
            EXPECT_NE(read->reason, JobReason::Overlay);
            EXPECT_FALSE(intersects(Rect{64, 64, 320, 160},
                                    Rect{read->crop.originX, read->crop.originY, read->crop.width, read->crop.height}))
                << "read over the picture";
            ++afterwards;
            core.onResult(read->jobId, {}, {}, now);
        }
    }
    EXPECT_FALSE(core.movingAreas().areas().empty());
}

TEST(ScreenTextSession, ThePointerOffEverySharedMonitorIsNotShared)
{
    // Wayland (contracts/interface.md): with one monitor of two shared, the
    // pointer on the other is "not shared"; unknown pointer or no list says nothing.
    const std::vector<Rect> shared{{0, 0, 1920, 1080}};
    EXPECT_FALSE(SessionCore::offSharedMonitors(Point{100, 100}, shared));
    EXPECT_TRUE(SessionCore::offSharedMonitors(Point{2000, 100}, shared));
    EXPECT_FALSE(SessionCore::offSharedMonitors(std::nullopt, shared));
    EXPECT_FALSE(SessionCore::offSharedMonitors(Point{2000, 100}, {}));
}