/**
 * @file kotoba_kanji_duel.hpp
 * @brief Kanji Duel round generation (#350).
 *
 * The player sees a prompt — a meaning or a reading — and four kanji drawn
 * from their strokes. One is right; the other three are its highest-scoring
 * lookalikes from the component-similarity engine (#176). That choice of
 * distractors is the whole game: 犬 as a wrong answer for 太 drills the
 * discrimination a learner's eye actually needs, where three random kanji
 * would only test whether they can read at all.
 *
 * This header is the pure half, in the Crossword mould (kotoba_crossword):
 * plain data in, a Round out, deterministic under a seed, no database and no
 * UI so the interesting rules — distractor bands, fairness, backfill — are
 * unit-testable with synthetic pools. The engine builds the pool from the
 * corpus and owns the round lifecycle; the window only draws.
 */

#pragma once

#include "kaiwa_api.hpp"
#include "nihongo/kanji_similarity.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba::KanjiDuel
{

/// One kanji the generator may use, with everything a round needs to know.
struct PoolEntry
{
    uint32_t codepoint = 0;
    std::string literal;
    /// KanjiVG decomposition (self-element already removed) + stroke count.
    Nihongo::KanjiComponents components;
    std::vector<std::string> meanings;
    std::vector<std::string> kun; ///< As KANJIDIC stores them (okurigana dots kept).
    std::vector<std::string> on;
    /// May this entry be the ANSWER? Curriculum scoping (#353) narrows
    /// answers to the learner's book while the whole pool stays available
    /// as distractors — a lookalike is a fair wrong choice whether or not
    /// the book has taught it yet.
    bool targetEligible = true;
};

enum class PromptKind
{
    Meaning,
    Reading,
};

struct Choice
{
    uint32_t codepoint = 0;
    std::string literal;
    /// Similarity to the target, 0 for the target itself and for stroke-count
    /// backfills. Shown nowhere in-game; kept for the result screen and tests.
    float similarity = 0.0f;
};

struct Round
{
    uint32_t targetCp = 0;
    std::string targetLiteral;
    PromptKind kind = PromptKind::Meaning;
    std::string prompt;
    std::vector<Choice> choices; ///< Shuffled; the target appears exactly once.
    int correctIndex = -1;
};

/// How alike the wrong answers are. The band is the difficulty: lookalikes
/// scoring 0.3 are "same neighbourhood", 0.8 are "twins".
struct Difficulty
{
    float minSimilarity = 0.30f;
    float maxSimilarity = 1.00f;
};

inline constexpr Difficulty kEasy{0.25f, 0.55f};
inline constexpr Difficulty kNormal{0.40f, 1.00f};
inline constexpr Difficulty kHard{0.60f, 1.00f};

/**
 * @brief Build one round from @p pool, deterministically under @p seed.
 *
 * @param forcedKind Restrict the prompt: nullopt mixes meaning and reading
 *        rounds; a concrete kind makes every round that kind, and kanji
 *        lacking that prompt (no meanings / no readings) are skipped as
 *        targets. Drilling readings and drilling meanings are different
 *        exercises, and the player picks which one they are doing.
 *
 * Rules, in order:
 *  - The target needs a decomposition and at least one prompt (meaning or
 *    reading); the kind is chosen from what it has.
 *  - Distractors come from mostSimilarKanji within the difficulty band.
 *  - FAIRNESS, non-negotiable: a distractor must not itself satisfy the
 *    prompt. In meaning mode it may not share the prompted meaning string;
 *    in reading mode it may not carry the prompted reading among its own
 *    kun/on. A round where two answers are defensibly correct teaches
 *    distrust, not kanji.
 *  - Too few in-band survivors are backfilled from same-stroke-count
 *    neighbours (±1 stroke), fairness-checked, never random.
 *
 * @return A 4-choice round, or nullopt when the pool cannot honestly
 *         produce one (fewer than 4 usable kanji after fairness).
 */
KAIWA_API std::optional<Round> generateRound(const std::vector<PoolEntry> &pool, uint32_t seed,
                                             Difficulty band = kNormal,
                                             std::optional<PromptKind> forcedKind = std::nullopt);

} // namespace Kotoba::KanjiDuel
