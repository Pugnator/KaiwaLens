/**
 * @file tst_review_scheduler.cc
 * @brief The scheduler's arithmetic and its two departures from SM-2.
 *
 * A scheduler is the easiest thing in a program to believe in without
 * evidence: it produces plausible numbers whatever it does, and the feedback
 * loop that would contradict it is months long. So these tests pin the
 * behaviour that would otherwise only be checked by vibes - that ease means
 * something over time, that failing a word never lengthens its interval, and
 * that four-choice wins cannot buy production-length intervals.
 *
 * Pure module: no corpus, no clock, no database.
 */
#include <gtest/gtest.h>

#include "nihongo/review_scheduler.hpp"

#include <vector>

namespace
{
using Review::Grade;
using Review::State;
using Review::Tier;

/// A word already in the schedule, so tests need not walk it there.
State established(double intervalDays, double ease = Review::kDefaultEase, int reps = 3)
{
    State s;
    s.reps = reps;
    s.ease = ease;
    s.intervalDays = intervalDays;
    s.tier = Tier::Production;
    return s;
}

TEST(ReviewScheduler, TheFirstTwoIntervalsAreFixedAndTheThirdUsesEase)
{
    // SM-2's opening is deliberately not ease-driven: one repetition is not
    // evidence of anything, so the first two gaps are the same for every word.
    State s;
    s = Review::review(s, Grade::Good, Tier::Recognition);
    EXPECT_DOUBLE_EQ(s.intervalDays, Review::kFirstIntervalDays);
    EXPECT_EQ(s.reps, 1);

    s = Review::review(s, Grade::Good, Tier::Recognition);
    EXPECT_DOUBLE_EQ(s.intervalDays, Review::kSecondIntervalDays);
    EXPECT_EQ(s.reps, 2);

    const double easeBefore = s.ease;
    s = Review::review(s, Grade::Good, Tier::Recognition);
    EXPECT_DOUBLE_EQ(s.intervalDays, Review::kSecondIntervalDays * easeBefore);
    EXPECT_EQ(s.reps, 3);
}

TEST(ReviewScheduler, APlainGoodLeavesEaseWhereItIs)
{
    // The property that makes ease mean anything: it drifts only when the
    // answer was better or worse than "right". If Good moved it, ease would
    // wander with review volume rather than with difficulty.
    const State before = established(30.0, 2.5);
    const State after = Review::review(before, Grade::Good, Tier::Production);
    EXPECT_DOUBLE_EQ(after.ease, before.ease);
}

TEST(ReviewScheduler, EasyRaisesEaseAndHardLowersIt)
{
    const State before = established(30.0, 2.5);
    EXPECT_GT(Review::review(before, Grade::Easy, Tier::Production).ease, before.ease);
    EXPECT_LT(Review::review(before, Grade::Hard, Tier::Production).ease, before.ease);
}

TEST(ReviewScheduler, EaseStaysInsideItsBounds)
{
    // Twenty consecutive failures must not drive ease below the floor, and
    // twenty successes must not send it to infinity. Both directions, because
    // an unbounded ease is how a scheduler quietly stops scheduling.
    State low;
    State high;
    for (int i = 0; i < 20; ++i)
    {
        low = Review::review(low, Grade::Again, Tier::Recognition);
        high = Review::review(high, Grade::Easy, Tier::Production);
    }
    EXPECT_GE(low.ease, Review::kMinEase);
    EXPECT_LE(high.ease, Review::kMaxEase);
}

TEST(ReviewScheduler, FailingAWordNeverLengthensItsInterval)
{
    // The one behaviour that would be actively harmful to get wrong: a word
    // you cannot remember must not be pushed further away.
    for (const double interval : {1.0, 6.0, 30.0, 180.0, 400.0})
    {
        const State before = established(interval);
        const State after = Review::review(before, Grade::Again, Tier::Production);
        EXPECT_LE(after.intervalDays, before.intervalDays) << "interval " << interval;
        EXPECT_DOUBLE_EQ(after.intervalDays, Review::kLapseIntervalDays);
        EXPECT_EQ(after.reps, 0) << "a lapse restarts the repetition count";
        EXPECT_EQ(after.lapses, before.lapses + 1);
    }
}

TEST(ReviewScheduler, ALapseCostsOneTierBelowWhereItWasTested)
{
    // The code comment promised this for two weeks while the code kept the
    // tier (#391). A word that failed at Production is not a Production
    // word; one that failed at Recognition has nowhere lower to go.
    State prod = established(30.0);
    prod.tier = Tier::Production;
    EXPECT_EQ(Review::review(prod, Grade::Again, Tier::Production).tier, Tier::CuedRecall);
    EXPECT_EQ(Review::review(prod, Grade::Again, Tier::Recognition).tier, Tier::Recognition)
        << "failing a four-choice question about a Production word drops it to the floor";

    State cued = established(30.0);
    cued.tier = Tier::CuedRecall;
    EXPECT_EQ(Review::review(cued, Grade::Again, Tier::CuedRecall).tier, Tier::Recognition);
    EXPECT_EQ(Review::review(cued, Grade::Again, Tier::Production).tier, Tier::Recognition)
        << "a lapse never leaves the word above where it sat";

    State rec = established(30.0);
    rec.tier = Tier::Recognition;
    EXPECT_EQ(Review::review(rec, Grade::Again, Tier::Recognition).tier, Tier::Recognition);
}

TEST(ReviewScheduler, ALapseDoesNotSendTheWordBackToNew)
{
    // Forgetting a word is not meeting it for the first time. Scheduling it
    // as new would spend the same attention twice.
    const State after = Review::review(established(90.0), Grade::Again, Tier::Production);
    EXPECT_GT(after.intervalDays, 0.0);
    EXPECT_GT(after.lapses, 0);
}

TEST(ReviewScheduler, RecognitionWinsCannotBuyProductionIntervals)
{
    // The second departure from SM-2, and the reason it exists: picking a
    // word out of four, over and over, is not evidence that it can be
    // produced.
    //
    // One promotion is intended - answering reliably at the current tier is
    // what earns a harder test next time. What must never happen is the
    // ladder being climbed all the way on four-choice answers, because
    // Production was never tested. So the word settles one step up and stops:
    // from CuedRecall onward a Recognition answer ranks BELOW the current
    // tier and buys nothing.
    State s;
    for (int i = 0; i < 20; ++i)
    {
        s = Review::review(s, Grade::Good, Tier::Recognition);
        EXPECT_NE(s.tier, Tier::Production) << "cheap evidence reached the top of the ladder";
    }
    EXPECT_EQ(s.tier, Tier::CuedRecall) << "it should settle exactly one step above where it was tested";
}

TEST(ReviewScheduler, ASuccessAtTheCurrentTierPromotesOneStep)
{
    State s;
    s = Review::review(s, Grade::Good, Tier::Recognition); // reps 1: no promotion yet
    EXPECT_EQ(s.tier, Tier::Recognition);

    s = Review::review(s, Grade::Good, Tier::Recognition);
    EXPECT_EQ(s.tier, Tier::CuedRecall);

    s = Review::review(s, Grade::Good, Tier::CuedRecall);
    EXPECT_EQ(s.tier, Tier::Production);

    // And it stops there rather than running off the end of the enum.
    s = Review::review(s, Grade::Good, Tier::Production);
    EXPECT_EQ(s.tier, Tier::Production);
}

TEST(ReviewScheduler, HardIsAPassButAGrudgingOne)
{
    const State before = established(40.0);
    const State good = Review::review(before, Grade::Good, Tier::Production);
    const State hard = Review::review(before, Grade::Hard, Tier::Production);
    EXPECT_LT(hard.intervalDays, good.intervalDays);
    EXPECT_GE(hard.intervalDays, Review::kFirstIntervalDays) << "a pass must still move forward";
    EXPECT_EQ(hard.reps, before.reps + 1) << "Hard is a success: the streak continues";
}

TEST(ReviewScheduler, SeedingUsesDistinctDaysAheadOfRawCount)
{
    // Six lookups in one sitting is one struggle; six across six days is six.
    const State oneSitting = Review::seedFromLookups({.count = 6, .distinctDays = 1});
    const State manyDays = Review::seedFromLookups({.count = 6, .distinctDays = 4});
    EXPECT_LT(manyDays.ease, oneSitting.ease);
}

TEST(ReviewScheduler, AWordLookedUpOnceStartsNearTheDefault)
{
    const State easy = Review::seedFromLookups({.count = 1, .distinctDays = 1});
    EXPECT_GT(easy.ease, Review::kDefaultEase - 0.3);
    EXPECT_LE(easy.ease, Review::kMaxEase);
}

TEST(ReviewScheduler, SeedingIsBoundedHoweverBadTheHistory)
{
    // A seed is an opening guess. One confident enough to be badly wrong
    // takes longer to recover from than it saves.
    const State awful = Review::seedFromLookups({.count = 500, .distinctDays = 400});
    EXPECT_GE(awful.ease, 1.8);
    EXPECT_LE(awful.ease, Review::kMaxEase);
    EXPECT_EQ(awful.reps, 0) << "seeding schedules nothing; it only sets the opening ease";
    EXPECT_DOUBLE_EQ(awful.intervalDays, 0.0);
}

TEST(ReviewScheduler, AnEmptyHistoryIsJustTheDefault)
{
    const State none = Review::seedFromLookups({});
    EXPECT_DOUBLE_EQ(none.ease, Review::kDefaultEase);
}

TEST(ReviewScheduler, DueArithmeticCountsDownAndGoesNegativeWhenOverdue)
{
    constexpr std::int64_t kDay = 86400;
    const State s = established(10.0);
    EXPECT_DOUBLE_EQ(Review::daysUntilDue(s, 0, 0), 10.0);
    EXPECT_DOUBLE_EQ(Review::daysUntilDue(s, 0, 4 * kDay), 6.0);
    EXPECT_DOUBLE_EQ(Review::daysUntilDue(s, 0, 10 * kDay), 0.0);
    EXPECT_LT(Review::daysUntilDue(s, 0, 30 * kDay), 0.0) << "overdue must read as overdue";
}

TEST(ReviewScheduler, AnUnscheduledWordIsDueNow)
{
    EXPECT_DOUBLE_EQ(Review::daysUntilDue(State{}, 0, 0), 0.0);
}

TEST(ReviewScheduler, GraduationNeedsProductionAndALongSurvivedInterval)
{
    State s = established(300.0, 2.5, 5);
    s.tier = Tier::Production;
    EXPECT_TRUE(Review::isGraduated(s));

    State shortInterval = s;
    shortInterval.intervalDays = 30.0;
    EXPECT_FALSE(Review::isGraduated(shortInterval));

    State recognitionOnly = s;
    recognitionOnly.tier = Tier::Recognition;
    EXPECT_FALSE(Review::isGraduated(recognitionOnly)) << "never produced is never graduated";

    State tooFew = s;
    tooFew.reps = 2;
    EXPECT_FALSE(Review::isGraduated(tooFew));
}

TEST(ReviewScheduler, AWordThatKeepsLeakingKeepsComingBack)
{
    // The end-to-end property the whole thing exists for: alternate failure
    // and success, and the word must never drift out to a long interval.
    State s;
    for (int i = 0; i < 12; ++i)
    {
        s = Review::review(s, Grade::Good, Tier::Recognition);
        s = Review::review(s, Grade::Again, Tier::Recognition);
        EXPECT_LE(s.intervalDays, Review::kSecondIntervalDays)
            << "a word being forgotten every other time must stay close";
    }
    EXPECT_GT(s.lapses, 10);
    EXPECT_FALSE(Review::isGraduated(s));
}
} // namespace
