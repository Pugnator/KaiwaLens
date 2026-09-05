/**
 * @file kotoba_gairaigo.hpp
 * @brief 外来語 → 和語 round generation (#364).
 *
 * A katakana loanword is shown; the player picks the native Japanese word
 * that means the same thing. デスク → 机, アース → 接地, インフルエンザ →
 * 風邪. The katakana half of the vocabulary is the half a beginner can
 * already half-read, and therefore the half they over-use; this drills the
 * word a Japanese speaker would actually reach for.
 *
 * JMdict records no link between a loanword and its native equivalent, so
 * the pairing is derived from the English glosses — see the engine's pool
 * builder for how, and why a single shared gloss is not enough evidence.
 * By the time a PoolEntry exists the pairing is settled; this module only
 * builds fair rounds from it.
 *
 * Pure half of the Crossword pattern: entries in, a Round out, deterministic
 * under a seed, no database and no UI.
 */

#pragma once

#include "kaiwa_api.hpp"
#include <nihongo/word_similarity.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba::Gairaigo
{

/// One settled loanword/native pairing.
struct PoolEntry
{
    std::string katakana;      ///< デスク — the prompt.
    std::string native;        ///< 机 — the answer, as written.
    std::string nativeReading; ///< つくえ — shown once the round is over.
    /// The English senses both words share. Two or more, by construction:
    /// one shared gloss pairs アース with 地球 (the planet) rather than 接地
    /// (electrical earth), because "earth" alone is ambiguous.
    std::vector<std::string> sharedGlosses;
    /// JMdict's recorded source language ("fre", "ger", …), empty when it
    /// records none — which is the common case for plain English borrowings.
    std::string sourceLanguage;
    /// 和製英語: English-looking but coined in Japan.
    bool wasei = false;
    /// The native word as the resemblance score sees it (spec 021 US3):
    /// its kanji, its reading, its kind. Wrong answers that share kanji or
    /// sound with the right one are offered first; empty features simply
    /// rank nothing, so a pool without them behaves as before.
    Nihongo::WordFeatures nativeFeatures;
};

struct Choice
{
    std::string native;
    std::string reading;
};

struct Round
{
    std::string prompt;          ///< The katakana word.
    std::vector<Choice> choices; ///< Shuffled; the answer appears exactly once.
    int correctIndex = -1;
    /// The shared meaning, revealed with the answer rather than given away
    /// in the prompt — the point is to know the word, not to translate.
    std::string gloss;
    std::string sourceLanguage;
    bool wasei = false;
};

/**
 * @brief Build one round from @p pool, deterministically under @p seed.
 *
 * FAIRNESS, as in the kanji games: a distractor may not share ANY gloss
 * with the target. アニメ pairs with 動画, and 漫画 would be defensible for
 * a learner reading "cartoon" — so any native whose senses overlap the
 * target's is excluded from the wrong answers rather than trusted to look
 * wrong. Distractors are also never the same word as the answer.
 *
 * @return A 4-choice round, or nullopt when the pool cannot honestly
 *         produce one (fewer than 4 usable entries after fairness).
 */
/**
 * Build one round. Wrong answers are fair (never a correct answer for the
 * prompt), distinct, and - when the pool carries features - the ones that
 * RESEMBLE the right answer (wordSimilarity >= `minScore`) come before the
 * shuffled rest. `minScore` is the R6 easy-band floor [H]; a 0.05
 * "lookalike" would teach a resemblance that does not exist, so nothing
 * below the floor is ranked, and the pool fills the remaining slots as it
 * always has.
 */
KAIWA_API std::optional<Round> generateRound(const std::vector<PoolEntry> &pool, uint32_t seed, float minScore = 0.20f);

} // namespace Kotoba::Gairaigo
