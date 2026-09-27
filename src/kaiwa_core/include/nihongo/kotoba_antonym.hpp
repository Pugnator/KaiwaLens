/**
 * @file kotoba_antonym.hpp
 * @brief The Antonym round, and the dictionary reference-cell parser it and
 *        cross_refs_by_id share (spec 021, research R2).
 *
 * JMdict records antonyms and cross-references as editor-curated text cells:
 * one or more references joined by '\n', each `word` or `word・N` where N is a
 * 1-based sense index. The same parser serves both, which is the point: the
 * cross-reference reader had been decoding that text column as an integer
 * for its whole life and returning nothing for all 34,808 values. A second
 * hand-rolled parser beside it is how the second one rots too.
 *
 * The round is the pure half, in the Kanji Duel mould: plain data in, a Round
 * out, deterministic under a seed, no database. The learner sees a word and
 * picks its recorded opposite among same-kind rivals ranked by resemblance
 * to the RIGHT answer (word_similarity.hpp), so a wrong answer is never
 * eliminable at a glance. Fairness is non-negotiable: every recorded
 * antonym of the prompt, every synonym, and every gloss-sharer is excluded
 * from the wrong answers, not only the one shown.
 */
#pragma once

#include "nihongo/word_similarity.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba::Antonym
{
/// One parsed dictionary reference: `インナー・1` → {"インナー", 1}.
struct Ref
{
    std::string word;
    std::optional<int> sense;
};

/// Split a SenseElement.ant / .xref cell into references. Empty cell → empty.
std::vector<Ref> parseReferenceCell(const std::string &cell);

/// A word as the round needs to know it.
struct Word
{
    uint32_t entryId = 0;
    std::string surface;
    std::string reading;
    std::vector<std::string> glosses; ///< English, sense order.
    Nihongo::WordKinds kinds;
    int level = 0;           ///< JLPT 1–5, 0 when unlisted.
    uint32_t commonness = 0; ///< priority_score_by_id.
    int band = 0;            ///< commonness tertile within the pool (R5).
};

/// A curated opposite: `word` (optionally one sense of it) ↔ `antonym`.
struct Pair
{
    Word word;
    std::optional<int> sense;
    Word antonym;
    std::optional<int> antonymSense;
    /// The gloss of the SENSE that recorded this antonym, resolved by the
    /// engine. An `ant` cell belongs to one sense - 猫 is the opposite of
    /// タチ in sense 6, not as "cat" - and a sense can carry several
    /// glosses, so this cannot be recovered from an index into Word::glosses.
    /// Empty falls back to the first gloss, which is what a corpus without
    /// sense numbers allows.
    std::string wordGloss{};
    std::string antonymGloss{};
};

struct Choice
{
    uint32_t entryId = 0;
    std::string surface;
    std::string reading;
    std::string gloss;
};

struct Round
{
    std::string prompt;
    std::string promptReading;
    /// The PROMPT's own gloss (sense-scoped when the reference named one):
    /// shown while playing so the learner knows which 大きい is meant,
    /// without showing what the answer means.
    std::string promptGloss;
    std::string gloss;           ///< What the ANSWER means. Result screen only.
    std::vector<Choice> choices; ///< Shuffled; the antonym appears exactly once.
    int correctIndex = -1;       ///< Engine-side only. Never serialised.
    uint32_t seed = 0;
    uint32_t promptEntryId = 0;
};

/// Everything that must never be a wrong answer for an entry: gloss-sharers,
/// recorded synonyms, and every recorded antonym. Supplied by the engine,
/// which owns the corpus; the round only obeys it.
using ExclusionFn = std::function<std::vector<uint32_t>(uint32_t entryId)>;

/**
 * Build one round from `pool` (curated pairs) and `candidates` (the level's
 * words with kinds), deterministically under `seed`.
 *
 * Rules, in order:
 *  - Pick a pair. Its antonym is the right answer; the prompt is the word.
 *  - Candidates for wrong answers: same kind as the antonym, not the prompt,
 *    not the antonym, not in `exclusion(prompt)` or `exclusion(antonym)`.
 *  - Rank by wordSimilarity to the ANTONYM within [minScore, maxScore]; take
 *    up to three. If fewer than one fair candidate survives, try another
 *    pair, then return nullopt rather than pad.
 *  - The gloss shown is the sense-scoped one when the reference named a
 *    sense, else the first.
 *
 * @param recentPrompts Prompt entry ids seen in the last few rounds, which
 *        this draw avoids. Each round used to be an INDEPENDENT uniform draw
 *        over the pool, so repeats arrived at the birthday-problem rate -
 *        roughly every sqrt(N) rounds - and a player reported exactly that.
 *        Ignored when avoiding it would leave nothing to choose from, because
 *        a repeated word beats a round that will not start.
 */
std::optional<Round> generateRound(const std::vector<Pair> &pool, const std::vector<Word> &candidates, uint32_t seed,
                                   float minScore, float maxScore, const ExclusionFn &exclusion,
                                   const std::vector<uint32_t> &recentPrompts = {});
} // namespace Kotoba::Antonym
