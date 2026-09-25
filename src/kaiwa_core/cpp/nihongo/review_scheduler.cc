/**
 * @file review_scheduler.cc
 * @brief SM-2 with a seeded opening and a tier that cannot inflate.
 *        See review_scheduler.hpp for why those two, and no more.
 */

#include "nihongo/review_scheduler.hpp"
#include "metrics/profiler.hpp"

#include <algorithm>
#include <cmath>

namespace Review
{
namespace
{
/// SM-2's ease adjustment, written from its published form rather than from
/// the table of magic numbers it is usually copied as. q is the quality of
/// the answer on SuperMemo's 0-5 scale; our four grades map onto the part of
/// that scale the games can actually observe.
double quality(Grade grade)
{
    switch (grade)
    {
    case Grade::Again:
        return 2.0; // below 3: a failure, and SM-2 restarts the repetition
    case Grade::Hard:
        return 3.0;
    case Grade::Good:
        return 4.0;
    case Grade::Easy:
        return 5.0;
    }
    return 4.0;
}

double adjustEase(double ease, Grade grade)
{
    const double q = quality(grade);
    // The SM-2 formula verbatim. At q=4 the term is zero, so a plain Good
    // leaves ease where it is - which is the property that makes ease mean
    // something over time rather than drifting.
    const double next = ease + (0.1 - (5.0 - q) * (0.08 + (5.0 - q) * 0.02));
    return std::clamp(next, kMinEase, kMaxEase);
}
} // namespace

State seedFromLookups(const LookupHistory &history)
{
    RECORD_CALL();
    State seeded;

    // Distinct days is the signal; count is the tie-break. Six lookups in one
    // sitting is one struggle with one word. Six lookups across six days is a
    // word that keeps winning.
    //
    // The scale is deliberately shallow - one ease step per struggling day,
    // floored well above kMinEase. This is an opening guess, and the reviews
    // themselves correct it within two or three passes; a seed confident
    // enough to be badly wrong would take longer to recover from than it
    // saves.
    const int days = std::max(0, history.distinctDays);
    double ease = kDefaultEase - 0.15 * static_cast<double>(std::min(days, 4));
    if (days <= 1 && history.count >= 4)
    {
        ease -= 0.1; // one day, many lookups: a hard word met once
    }
    seeded.ease = std::clamp(ease, 1.8, kMaxEase);
    return seeded;
}

State review(const State &current, Grade grade, Tier tier)
{
    RECORD_CALL();
    State next = current;
    next.ease = adjustEase(current.ease, grade);

    if (grade == Grade::Again)
    {
        // Forgotten. SM-2 restarts the repetition count; the interval does
        // not go to zero because the word is not new - it is leaking, and
        // tomorrow is soon enough to find out whether the reminder took.
        next.reps = 0;
        next.lapses = current.lapses + 1;
        next.intervalDays = kLapseIntervalDays;
        // A lapse also costs the tier: the word has just been shown not to
        // be known at the tier it was tested at, so it drops one step below
        // that - never below Recognition, and never above where it already
        // sat. (This comment described the rule for two weeks while the
        // code kept the tier; the test pins it now, #391.)
        const int tested = std::min(static_cast<int>(tier), static_cast<int>(current.tier));
        next.tier = static_cast<Tier>(std::max(static_cast<int>(Tier::Recognition), tested - 1));
        return next;
    }

    next.reps = current.reps + 1;
    if (next.reps == 1)
    {
        next.intervalDays = kFirstIntervalDays;
    }
    else if (next.reps == 2)
    {
        next.intervalDays = kSecondIntervalDays;
    }
    else
    {
        next.intervalDays = current.intervalDays * next.ease;
    }

    // Hard is a pass, but a grudging one: it should not buy the full ease
    // multiplier. SM-2 proper has no Hard; this is the smallest honest way to
    // represent "right, but it took a hint".
    if (grade == Grade::Hard)
    {
        next.intervalDays = std::max(kFirstIntervalDays, next.intervalDays * 0.6);
    }

    // Promotion, and the rule that keeps it honest: a success only advances
    // the tier when it was earned AT or ABOVE the current one. Four-choice
    // wins cannot walk a word up to Production, because they never tested it
    // there. Nothing here promotes past Production.
    if (static_cast<int>(tier) >= static_cast<int>(current.tier) && next.reps >= 2)
    {
        const int promoted = std::min(static_cast<int>(current.tier) + 1, static_cast<int>(Tier::Production));
        next.tier = static_cast<Tier>(promoted);
    }

    return next;
}

double daysUntilDue(const State &state, std::int64_t lastReviewedUnix, std::int64_t nowUnix)
{
    RECORD_CALL();
    if (state.intervalDays <= 0.0)
    {
        return 0.0; // never scheduled: due now
    }
    constexpr double kSecondsPerDay = 86400.0;
    const double elapsedDays = static_cast<double>(nowUnix - lastReviewedUnix) / kSecondsPerDay;
    return state.intervalDays - elapsedDays;
}

bool isGraduated(const State &state)
{
    RECORD_CALL();
    // Tested cold, several times, and not leaking lately. The interval bound
    // is the real test: an eight-month gap survived at Production is a word
    // the learner has, and continuing to schedule it spends attention that
    // belongs to the words they do not.
    constexpr double kGraduationIntervalDays = 240.0;
    return state.tier == Tier::Production && state.reps >= 5 && state.intervalDays >= kGraduationIntervalDays;
}

} // namespace Review
