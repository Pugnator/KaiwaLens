/**
 * @file kanji_similarity.hpp
 * @brief Visual similarity between kanji from shared components (#176).
 *
 * 未/末, 大/太, 語/悟 — kanji that trip learners are the ones built from the
 * same parts. KanjiVG decomposes every character into its component tree
 * (語 → 言, 吾 → 五, 口), and that decomposition is a better notion of
 * "looks similar" than any pixel metric: it is the structure a reader's eye
 * actually parses.
 *
 * The score is multiset-Jaccard over components, damped by stroke-count
 * distance. Multiset, not set: 品 shares one 口 with 只 and three with 囎,
 * and collapsing that to "has 口" would rank both the same. Stroke damping
 * separates pairs like 一/十 that share everything they have (one component)
 * but are visibly different sizes of thing.
 */

#pragma once

#include "kaiwa_api.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Nihongo
{

/// One kanji's decomposition, as the similarity functions consume it.
struct KanjiComponents
{
    /// Codepoint of the kanji itself.
    uint32_t codepoint = 0;
    /// KanjiVG elements below the top level — the parts, not the whole.
    /// Order irrelevant; duplicates meaningful (品 has 口 three times).
    std::vector<std::string> parts;
    /// Stroke count, 0 when unknown.
    uint32_t strokes = 0;
};

/**
 * @brief Similarity in [0, 1] between two decomposed kanji.
 *
 * Multiset Jaccard over @ref KanjiComponents::parts, multiplied by a stroke
 * factor of 1 − min(Δstrokes, 8)/10 (so 8+ strokes of difference still
 * leaves a fifth of the score — 話 and 語 differ by exactly their phonetic
 * and should survive).
 *
 * Zero when either part list is empty: a kanji KanjiVG could not decompose
 * has no structural evidence either way, and inventing similarity from
 * stroke count alone produces confident nonsense.
 */
KAIWA_API float kanjiSimilarity(const KanjiComponents &a, const KanjiComponents &b);

/// One scored neighbour of a kanji.
struct SimilarKanji
{
    uint32_t codepoint = 0;
    float score = 0.0f;
};

/**
 * @brief The @p limit most similar kanji to @p target from @p pool.
 *
 * Brute force over the pool, on purpose: the caller (the pack generator in
 * kaiwa_cli) runs this offline over at most a few thousand kanji, and an
 * inverted index would be optimising a batch tool nobody waits on.
 *
 * @param minScore Neighbours scoring below this are dropped even when the
 *        list is short — a pack padded with 0.05-score "lookalikes" teaches
 *        confusion that does not exist.
 */
KAIWA_API std::vector<SimilarKanji> mostSimilarKanji(const KanjiComponents &target,
                                                     const std::vector<KanjiComponents> &pool, std::size_t limit,
                                                     float minScore = 0.25f);

} // namespace Nihongo
