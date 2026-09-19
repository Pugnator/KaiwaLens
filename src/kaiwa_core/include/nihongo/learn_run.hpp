/**
 * @file learn_run.hpp
 * @brief A daily run of new words — acquisition, not review.
 *
 * Every KotobaBattle mode assumes the player already knows the word; this is
 * the missing step before them. A run deals a batch of words the learner has
 * never met from the JLPT lists, ordered so that a new word arrives next to a
 * kanji the learner already holds, and presents each one inside a real
 * sentence with the known parts pointed out. The learner guesses the meaning
 * before it is revealed. Guessing is the point: producing "school" from
 * 学 + 校 + a sentence is learning; reading "school" off a card is not.
 *
 * What this module deliberately does NOT do: schedule anything. There are no
 * intervals and no due dates. The only state is the list of words the learner
 * has met, and that exists so the next batch can lean on it.
 *
 * Headless. The terminal driver is kaiwa_cli `learn`; the numbers that decide
 * whether the ordering does what it claims come from simulateDays().
 */
#pragma once

#include "kaiwalens.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace Search
{
class DictSearch;
}

namespace Kotoba::Learn
{

/// One kanji of a word, with what the learner already has on it.
struct Part
{
    std::string kanji;
    std::vector<std::string> meanings; ///< KANJIDICT, first few.
    std::vector<std::string> knownIn;  ///< Met words carrying this kanji, up to 3.
    bool known() const
    {
        return !knownIn.empty();
    }
};

/// A word as it is dealt: everything the encounter screen needs.
struct Card
{
    std::string word;    ///< As the JLPT list spells it.
    std::string reading; ///< JMdict, first reading.
    std::vector<std::string> gloss; ///< JMdict senses, first few.
    std::string sentence;   ///< Tatoeba JPN, or empty when none.
    std::string sentenceEn; ///< Its English, or empty.
    std::vector<Part> parts; ///< The kanji in the word, in order.
    int level = 0;           ///< 5..3.

    int knownParts() const;
};

/// Deal @p count unmet words from @p levels (tried in the order given, so
/// {5, 4, 3} exhausts N5 before touching N4), each resolved against JMdict
/// and Tatoeba.
///
/// Ordering: greedy on kanji overlap with @p met plus the batch so far, with
/// every fourth slot taken by the next unseen word regardless, so kana-only
/// words and isolated kanji still flow in. The same seed deals the same run.
/// @return false with @p err set when no dictionary or nothing left to learn.
KAIWA_API bool dealBatch(Search::DictSearch &search, const std::vector<int> &levels,
                         const std::set<std::string> &met, int count, uint32_t seed, std::vector<Card> &out,
                         std::string &err);

/// Does a free-text guess land on any of the word's glosses? Case-blind,
/// content words only, containment counts ("changeover" matches "change").
/// Loose on purpose: the learner is producing meaning, not spelling.
KAIWA_API bool guessMatches(const std::string &guess, const std::vector<std::string> &gloss);

/// The encounter: sentence with the word marked, and the parts the learner
/// already holds, named. Nothing about this word's meaning or reading.
KAIWA_API std::string renderEncounter(const Card &card);

/// The reveal: reading, meaning, the sentence's English, and the parts that
/// were new.
KAIWA_API std::string renderReveal(const Card &card);

/// Progress file: one met word per line, UTF-8. Missing file = nothing met.
KAIWA_API bool loadMet(const std::string &path, std::set<std::string> &met);
KAIWA_API bool saveMet(const std::string &path, const std::set<std::string> &met);

/// What dealBatch's ordering buys, measured: deal @p days consecutive
/// batches, marking each as met, and report per day how many cards arrived
/// with at least one kanji the learner already held.
struct DayStats
{
    int day = 0;
    int cards = 0;
    int withKnownPart = 0;
    int kanaOnly = 0;
    int withSentence = 0;
};
KAIWA_API std::vector<DayStats> simulateDays(Search::DictSearch &search, const std::vector<int> &levels,
                                             int perDay, int days, uint32_t seed, std::string &err);

} // namespace Kotoba::Learn
