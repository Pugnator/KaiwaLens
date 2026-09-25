/**
 * @file review_scheduler.hpp
 * @brief When a word should be seen again (docs/REPETITION-DESIGN.md).
 *
 * SM-2, with two departures the design note argues for. The algorithm is
 * forty years old and well understood; the interesting decisions here are
 * about what feeds it, not about the arithmetic.
 *
 * Departure 1 — a card does not start blank. Every other deck tool meets a
 * word for the first time at review; KaiwaLens has usually watched the
 * learner look it up while reading, and how hard it proved then is a better
 * opening guess than a constant. seedFromLookups() turns that history into a
 * starting ease.
 *
 * Departure 2 — the grade carries which KIND of recall was tested. Picking a
 * word out of four is not producing it from nothing, and an interval earned
 * at recognition should not be spent as though it were earned at production.
 * Tier travels with the review so §7's retention curve can be cut by it, and
 * so a word cannot be promoted past the tier it has actually been tested at.
 *
 * Pure module, in the sense the rest of the tree uses the word: plain data
 * in, plain data out, deterministic, no database, no clock, no UI. The caller
 * supplies "now" so the tests can supply a different one.
 */
#pragma once

#include "kaiwa_api.hpp"

#include <cstdint>
#include <string>

namespace Review
{

/// How the word was tested. Recognition is cheap and produces cheap evidence;
/// production is the claim that the word is actually known.
enum class Tier : int
{
    Recognition = 0, ///< Four choices: Gairaigo, Homophone Duel, Antonym, Kanji Duel.
    CuedRecall = 1,  ///< The sentence is the cue: Cloze, Pattern Hunt.
    Production = 2,  ///< Cold: kana Wordle, Sentence Builder, Kanji Forge.
};

/// SM-2's four-way answer. Deliberately not a 0-5 scale: the games can tell
/// these four apart honestly, and a six-point self-report they cannot observe
/// would be invented precision.
enum class Grade : int
{
    Again = 0, ///< Wrong. The interval collapses.
    Hard = 1,  ///< Right, but slowly or with a hint.
    Good = 2,  ///< Right.
    Easy = 3,  ///< Right, first attempt, no hint.
};

/// Everything the scheduler needs to know about one word. Days rather than
/// timestamps: the unit a learner reasons in, and it keeps the arithmetic
/// inspectable in a test.
struct State
{
    int reps = 0;              ///< Consecutive successful reviews. Reset by Again.
    int lapses = 0;            ///< Times it has been forgotten. Never reset.
    double ease = 2.5;         ///< SM-2 E-Factor. Clamped to [kMinEase, kMaxEase].
    double intervalDays = 0.0; ///< 0 means "not yet scheduled".
    Tier tier = Tier::Recognition;
};

/// The bounds. Named because a magic 1.3 in the middle of a formula is how
/// scheduling code becomes folklore.
inline constexpr double kMinEase = 1.3;
inline constexpr double kMaxEase = 3.0;
inline constexpr double kDefaultEase = 2.5;
/// First two intervals are fixed in SM-2; ease only starts to matter after.
inline constexpr double kFirstIntervalDays = 1.0;
inline constexpr double kSecondIntervalDays = 6.0;
/// A lapse does not go back to zero - the word is not new, it is leaking.
inline constexpr double kLapseIntervalDays = 1.0;

/// What the lookup log knows before the first review (§5.2).
struct LookupHistory
{
    int count = 0;        ///< Deliberate lookups, debounced.
    int distinctDays = 0; ///< Days on which it was looked up.
};

/**
 * @brief The opening state for a word, informed by how hard it already was.
 *
 * A word looked up once is nearly known; one looked up six times across four
 * days is not, and starting both at 2.5 wastes the evidence. Distinct days
 * matter more than raw count: six lookups in one sitting is one struggle,
 * six across six days is six.
 */
KAIWA_API State seedFromLookups(const LookupHistory &history);

/**
 * @brief Advance a word's state after one review.
 *
 * @param current  the state before this review
 * @param grade    how it went
 * @param tier     what kind of recall was actually tested
 * @return the state after, including the next interval
 *
 * Tier is not allowed to inflate. A success promotes exactly one step, and
 * only when it was earned AT or ABOVE the current tier - so answering
 * reliably where the word currently sits earns a harder test next time, and
 * an answer from below buys nothing. A run of four-choice wins therefore
 * settles one step up and stops, rather than walking a word to Production it
 * has never been asked to produce.
 *
 * A lapse costs a tier: an Again answer at tier T leaves the word one step
 * below T (never below Recognition, never above where it sat). A word that
 * cannot be recognised is not a word to ask for in production next time.
 */
KAIWA_API State review(const State &current, Grade grade, Tier tier);

/**
 * @brief Days from `now` until this word is due; negative means overdue.
 *
 * @param state     the word
 * @param lastReviewedUnix  when it was last reviewed, seconds since epoch
 * @param nowUnix   the caller's clock
 */
KAIWA_API double daysUntilDue(const State &state, std::int64_t lastReviewedUnix, std::int64_t nowUnix);

/// True when the word has earned its way out of the queue: seen enough times,
/// at production, without leaking. The system should be able to remove work
/// (§5.6), not only add it.
KAIWA_API bool isGraduated(const State &state);

} // namespace Review
