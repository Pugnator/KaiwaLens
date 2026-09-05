/**
 * @file kotoba_cloze.hpp
 * @brief Cloze Review round generation (#368).
 *
 * The review mode the lookup log exists to feed: a word the player keeps
 * looking up is blanked out of a real Tatoeba sentence, the English
 * translation is the clue, and four words compete for the blank. Recalling
 * a word INTO a sentence is a harder act than recognising it on a card —
 * and the sentence is the same kind of place the word was actually met.
 *
 * The blank is found by token boundary, never by substring: looking for 車
 * in 電車で行く must not blank the middle of 電車. The engine tokenizes;
 * this module walks the tokens (whose concatenation rebuilds the sentence
 * exactly — the Sentence Builder invariant) to the byte range to cut.
 *
 * Fairness invariant, as everywhere in the game: no distractor may be
 * defensible. A distractor is rejected when it appears anywhere in the
 * sentence (the answer would be sitting in plain sight — or worse, also
 * fit) and when it shares an English gloss with the target (母 vs お母さん
 * would both fill "my ___ is a teacher").
 *
 * Pure half of the Crossword pattern: strings in, a Round out,
 * deterministic under a seed, no DB and no UI. Word selection (the forget
 * queue) and sentence finding live in the engine, where the corpus is.
 */

#pragma once

#include "kaiwa_api.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba::Cloze
{

/// One word that can stand in a round: the answer or a distractor.
struct Candidate
{
    std::string surface; ///< As written — the button label.
    std::string reading; ///< Kana, revealed with the result.
    std::string meaning; ///< English gloss — fairness input and result card.
};

/// One sentence token, for the hoverable sentence view: the words around
/// the blank can be as unknown as the blanked one. buildRound fills the
/// texts; the engine fills reading/meaning for dictionary-matched tokens
/// (empty otherwise). The view masks the blank token while the round is
/// live — its info would be the answer.
struct Token
{
    std::string text;
    std::string reading; ///< Kana, "" when it would repeat the text.
    std::string meaning; ///< Short English gloss, "" when unmatched.
};

struct Round
{
    std::string sentence;    ///< The original, word intact (the answer).
    std::string blanked;     ///< The sentence with the word cut to 〔？〕.
    std::string translation; ///< English clue that makes the blank decidable.
    /// Four candidates; exactly one fills the blank.
    std::vector<Candidate> choices;
    int correctIndex = -1;
    /// The sentence's tokens, in order; texts concatenate to @ref sentence.
    std::vector<Token> tokens;
    /// Index into @ref tokens of the blanked word.
    int blankTokenIndex = -1;
    uint32_t tatoebaId = 0;
};

/**
 * @brief True when two JMdict-style gloss strings share a sense.
 *
 * Glosses are split on ';' and ',', trimmed and lowercased; one exact
 * phrase in common is overlap. Same bar as the Gairaigo pairing — words
 * that share an English sense would both fit the same blank.
 */
KAIWA_API bool glossesOverlap(const std::string &a, const std::string &b);

/**
 * @brief Reorder `candidates` so the ones that RESEMBLE `target` come first.
 *
 * Spec 021 US3: buildRound takes wrong answers in the order given, so the
 * caller decides what a learner is likely to see. This puts candidates with
 * wordSimilarity(target) >= `minScore` first, highest first, and leaves the
 * rest in their original (shuffled) order. Resemblance is computed from the
 * surface's kanji and the reading alone - Candidate carries no kind, and the
 * score says so by not rewarding one. Nothing is removed: fairness stays
 * buildRound's job.
 */
KAIWA_API std::vector<Candidate> preferSimilar(const Candidate &target, std::vector<Candidate> candidates,
                                               float minScore = 0.20f);

/**
 * @brief Build one round from an already-found sentence.
 *
 * @param tokens The sentence's tokenization; concatenated tokens must
 *        rebuild @p sentence exactly (the invariant is checked, never
 *        papered over) and one token must equal @p target.surface — the
 *        first such token is the blank.
 * @param candidates Distractor supply, tried in the given order (the
 *        engine shuffles). Rejected: empty surfaces, the target itself,
 *        duplicates, anything appearing in the sentence, and any gloss
 *        overlap with the target. Refuses (nullopt) when fewer than 3
 *        survive.
 *
 * Deterministic under @p seed, which orders the four choices.
 */
KAIWA_API std::optional<Round> buildRound(const std::string &sentence, const std::string &translation,
                                          const Candidate &target, const std::vector<std::string> &tokens,
                                          const std::vector<Candidate> &candidates, uint32_t tatoebaId, uint32_t seed);

} // namespace Kotoba::Cloze
