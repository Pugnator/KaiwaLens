/**
 * @file learn_run.hpp
 * @brief A daily run of new words — acquisition, not review.
 *
 * Every KotobaBattle mode assumes the player already knows the word; this is
 * the missing step before them. A run deals a day's words the learner has
 * never met from the JLPT lists, in clusters around one kanji each, and
 * presents each word inside a real sentence with the parts the learner
 * already holds pointed out. The learner guesses the meaning before it is
 * revealed. Guessing is the point: producing "school" from 学 + 校 + a
 * sentence is learning; reading "school" off a card is not.
 *
 * The shape follows the books in docs/books, not taste:
 *
 *  - A cluster is 3–5 words on one anchor kanji. Johnson (Designing with the
 *    Mind in Mind, ch. 7) puts working memory at four plus or minus one;
 *    Koster (A Theory of Fun) says a game teaches by handing over one pattern
 *    at a time and lets the player chunk it. The anchor is the chunk.
 *  - Anchors come in the order of the learner's own textbook (Nihongo
 *    Challenge N5 → N4, via the curriculum pack) before anything else. The
 *    book's lesson order is a curriculum somebody tested; frequency is not.
 *  - "You hold 学 from 学生" is knowledge in the world (Norman, ch. 3). It
 *    is a reminder, and reminders are meant to be outgrown: once a kanji
 *    has been held in a few words the examples stop and only the fact that
 *    it is held remains, so the knowledge moves into the head.
 *  - A miss costs an opportunity, not a penalty. Koster: failure must have
 *    a cost, if only that there are no do-overs on the same attempt.
 *    Johnson (ch. 11): when risk is low people explore more and learn
 *    more. So a missed word is met again the same day in a different
 *    sentence — a second look, never a third, never scored as a first.
 *  - The learner picks which cluster to take next. Schell's Lens of Goals
 *    asks whether players get to decide on their own goals; Koster's
 *    checklist starts with preparation. One small real choice per cluster
 *    is the cheapest way to have both.
 *
 * What this module deliberately does NOT do: schedule anything. There are no
 * intervals and no due dates. The only state is the list of words the learner
 * has met, and that exists so the next day can lean on it.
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
    int heldCount = 0;                 ///< Met words carrying this kanji.
    std::vector<std::string> heldIn{}; ///< A few of them — empty once the reminder has faded.
    bool held() const
    {
        return heldCount > 0;
    }
};

/// A word as it is dealt: everything the encounter screen needs.
struct Card
{
    std::string word;               ///< As the JLPT list spells it.
    std::string reading;            ///< JMdict, first reading.
    std::vector<std::string> forms; ///< Spellings Tatoeba may file it under: the word, then the entry's kanji forms.
    std::vector<std::string> gloss; ///< Every JMdict sense, parentheticals dropped; the reveal shows the first few.
    std::string sentence;           ///< Tatoeba JPN, or empty when none.
    std::string sentenceEn;         ///< Its English, or empty.
    std::vector<Part> parts;        ///< The kanji in the word, in order.
    int level = 0;                  ///< 5..3.

    int heldParts() const
    {
        int n = 0;
        for (const Part &p : parts)
        {
            n += p.held() ? 1 : 0;
        }
        return n;
    }
};

/// Words that share one kanji, dealt together so the kanji is the chunk.
struct Cluster
{
    std::string anchor;
    std::vector<std::string> anchorMeanings;
    int lesson = 0;       ///< Textbook lesson, 0 when the anchor is not in the books.
    std::string textbook; ///< "N5" or "N4" when it is.
    std::vector<Card> cards;
};

/// One day: clusters in the order they are offered, plus a few words that
/// belong to no cluster (kana-only, or a kanji nobody else uses yet).
struct Day
{
    std::vector<Cluster> clusters;
    std::vector<Card> loose;
    int size() const
    {
        int n = static_cast<int>(loose.size());
        for (const Cluster &c : clusters)
        {
            n += static_cast<int>(c.cards.size());
        }
        return n;
    }
};

/// Deal about @p count unmet words from @p levels (tried in the order given,
/// so {5, 4, 3} exhausts N5 before touching N4), each resolved against JMdict
/// and Tatoeba. The same seed deals the same day.
/// @return false with @p err set when no dictionary or nothing left to learn.
KAIWA_API bool dealDay(Search::DictSearch &search, const std::vector<int> &levels, const std::set<std::string> &met,
                       int count, uint32_t seed, Day &out, std::string &err);

/// Fill in what the learner holds on each part of @p card, from @p met.
/// Called right before a card is shown, so a word met earlier the same day
/// counts. The examples fade once a kanji is held in enough words.
KAIWA_API void annotate(Card &card, const std::set<std::string> &met);

/// Swap in a different example sentence for the second look.
/// @return false when the corpus has no other sentence for this word.
KAIWA_API bool otherSentence(Search::DictSearch &search, Card &card);

/// Does a free-text guess land on any of the word's glosses? Case-blind,
/// content words only, containment counts ("changeover" matches "change").
/// Loose on purpose: the learner is producing meaning, not spelling.
KAIWA_API bool guessMatches(const std::string &guess, const std::vector<std::string> &gloss);

/// The offer line for a cluster: anchor, its meanings, where the book puts
/// it, how many words. Nothing about the words themselves.
KAIWA_API std::string renderAnchor(const Cluster &cluster);

/// The encounter: sentence with the word marked, and the parts the learner
/// already holds, named. Nothing about this word's meaning or reading.
KAIWA_API std::string renderEncounter(const Card &card);

/// The reveal: reading, meaning, the sentence's English, and the parts that
/// were new.
KAIWA_API std::string renderReveal(const Card &card);

/// Progress file: one met word per line, UTF-8. Missing file = nothing met.
KAIWA_API bool loadMet(const std::string &path, std::set<std::string> &met);
KAIWA_API bool saveMet(const std::string &path, const std::set<std::string> &met);

/// What the dealing buys, measured: deal @p days consecutive days, marking
/// each as met, and report per day how many cards arrived with at least one
/// kanji the learner already held, and how many anchors came from the books.
struct DayStats
{
    int day = 0;
    int cards = 0;
    int withHeldPart = 0;
    int kanaOnly = 0;
    int withSentence = 0;
    int clusters = 0;
    int textbookAnchors = 0;
};
KAIWA_API std::vector<DayStats> simulateDays(Search::DictSearch &search, const std::vector<int> &levels, int perDay,
                                             int days, uint32_t seed, std::string &err);

} // namespace Kotoba::Learn
