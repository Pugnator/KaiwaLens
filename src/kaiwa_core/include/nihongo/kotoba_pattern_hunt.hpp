/**
 * @file kotoba_pattern_hunt.hpp
 * @brief Pattern Hunt round generation (#353 phase 2).
 *
 * A Tatoeba sentence containing this lesson's grammar pattern is shown with
 * the pattern blanked; the English translation is the context; four pattern
 * choices from the book compete for the blank. This is the grammar pack's
 * game: ～ので vs ～のに in an actual sentence, with the translation making
 * the choice decidable — exactly the discrimination the book's lessons 21–40
 * drill.
 *
 * The book prints patterns as templates: ～ので、… is "something + ので +
 * clause". The NEEDLE — the literal text that appears in sentences — is the
 * longest run between template marks. Meta-titled entries (可能表現,
 * 尊敬表現) have no ～ and no literal presence, so they never generate
 * rounds; they remain in the pack as the learner's map of the book.
 *
 * Pure half of the Crossword pattern: entries and a sentence in, a Round
 * out, deterministic under a seed, no DB and no UI. Finding sentences that
 * contain a needle is the engine's job, where the corpus is.
 */

#pragma once

#include "kaiwa_api.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba::PatternHunt
{

/// One usable pattern: the book's printed form plus its extracted needle.
struct PatternEntry
{
    std::string pattern; ///< As printed: ～ので、…
    std::string needle;  ///< What sentences actually contain: ので
    int lesson = 0;
    int page = 0; ///< Book page, for the result screen's cross-reference.
};

struct Round
{
    std::string sentence;    ///< The original, pattern intact (the answer).
    std::string blanked;     ///< The sentence with the needle replaced by 〔？〕.
    std::string translation; ///< English context that makes the choice decidable.
    /// Four pattern display strings; exactly one fills the blank.
    std::vector<std::string> choices;
    int correctIndex = -1;
    std::string patternName; ///< The winning pattern, as printed.
    int lesson = 0;
    int page = 0;
    uint32_t tatoebaId = 0;
};

/**
 * @brief Extract the literal needle from a printed pattern.
 *
 * Splits on the template marks (～ … 、 。 ／ （） () ＋ and spaces) and
 * returns the longest remaining run — ～つもりです／～予定です yields
 * つもりです. Returns "" for patterns that cannot generate rounds: no ～
 * (a meta-title, not a template) or a longest run under 2 codepoints
 * (blanking a single ば teaches nothing).
 */
KAIWA_API std::string needleFor(const std::string &pattern);

/**
 * @brief Build one round from an already-found sentence.
 *
 * @param entry The pattern this round drills; its needle must occur in
 *        @p sentence (checked — nullopt otherwise).
 * @param pool Every usable pattern in the book, for distractors: same-lesson
 *        patterns first (the book's own contrast set), backfilled from the
 *        rest. FAIRNESS: a distractor's needle must not occur anywhere in
 *        the sentence — if のに is already there, のに cannot be a wrong
 *        answer — and duplicate needles (なら appears in two lessons) count
 *        once.
 *
 * The first needle occurrence is blanked. Deterministic under @p seed.
 * Refuses when fewer than 3 fair distractors exist.
 */
KAIWA_API std::optional<Round> buildRound(const std::string &sentence, const std::string &translation,
                                          const PatternEntry &entry, const std::vector<PatternEntry> &pool,
                                          uint32_t tatoebaId, uint32_t seed);

} // namespace Kotoba::PatternHunt
