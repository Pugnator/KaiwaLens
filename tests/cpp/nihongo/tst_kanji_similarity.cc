/**
 * @file tst_kanji_similarity.cc
 * @brief Component-overlap kanji similarity (issue #176).
 *
 * Decompositions here are the real ones from the imported KanjiVG table
 * (KanjiVG_group), so the classic confusion pairs double as a record of what
 * the data says.
 */

#include <gtest/gtest.h>

#include "nihongo/kanji_similarity.hpp"

#include <vector>

namespace
{
using Nihongo::KanjiComponents;
using Nihongo::kanjiSimilarity;
using Nihongo::mostSimilarKanji;

// Real decompositions (KanjiVG_group, parts below the top element).
const KanjiComponents kDai{0x5927, {}, 3};                                   // 大 — atomic, no parts
const KanjiComponents kTai{0x592A, {"大", "丶"}, 4};                         // 太 = 大 + 丶
const KanjiComponents kInu{0x72AC, {"大", "丶"}, 4};                         // 犬 = 大 + 丶 (different placement)
const KanjiComponents kGo{0x8A9E, {"言", "口", "吾", "五", "二", "口"}, 14}; // 語
const KanjiComponents kSatoru{0x609F, {"忄", "吾", "五", "口"}, 10};         // 悟
const KanjiComponents kShina{0x54C1, {"口", "口", "口"}, 9};                 // 品
const KanjiComponents kTada{0x53EA, {"口", "ハ"}, 5};                        // 只
const KanjiComponents kIchi{0x4E00, {"一"}, 1};                              // 一 (self-part in data)
const KanjiComponents kJuu{0x5341, {"十"}, 2};                               // 十

TEST(KanjiSimilarity, SharedComponentsScoreHigh)
{
    // 太 and 犬 are the same two parts arranged differently — the archetypal
    // learner confusion. Component similarity is 1.0; strokes match.
    EXPECT_NEAR(kanjiSimilarity(kTai, kInu), 1.0f, 1e-4f);
}

TEST(KanjiSimilarity, PartialOverlapScoresBetweenZeroAndOne)
{
    // 語 and 悟 share 吾/五/口 through the same phonetic.
    const float s = kanjiSimilarity(kGo, kSatoru);
    EXPECT_GT(s, 0.2f);
    EXPECT_LT(s, 0.9f);
}

TEST(KanjiSimilarity, MultisetCountsRepeatedParts)
{
    // 品 has three 口; 只 has one. The intersection must count one 口, not
    // "both contain 口" — and the two extra 口 must widen the union.
    const float s = kanjiSimilarity(kShina, kTada);
    // intersection 1, union 3 + 2 - 1 = 4 → jaccard 0.25, strokes Δ4 → ×0.6
    EXPECT_NEAR(s, 0.25f * 0.6f, 1e-4f);
}

TEST(KanjiSimilarity, UndecomposableKanjiHasNoNeighbours)
{
    // 大 has no parts in KanjiVG. Stroke count alone must not manufacture
    // similarity — an empty decomposition is "no evidence", not "plain".
    EXPECT_EQ(kanjiSimilarity(kDai, kTai), 0.0f);
    EXPECT_EQ(kanjiSimilarity(kTai, kDai), 0.0f);
}

TEST(KanjiSimilarity, StrokeDistanceDamps)
{
    // Same single shared part, growing stroke gap → falling score.
    const KanjiComponents a{1, {"口"}, 3};
    const KanjiComponents near{2, {"口"}, 4};
    const KanjiComponents far{3, {"口"}, 11};
    EXPECT_GT(kanjiSimilarity(a, near), kanjiSimilarity(a, far));
    // The cap: 8+ strokes of gap still leaves a fifth of the score.
    EXPECT_NEAR(kanjiSimilarity(a, far), 1.0f * 0.2f, 1e-4f);
}

TEST(KanjiSimilarity, SelfIsNotANeighbour)
{
    EXPECT_EQ(kanjiSimilarity(kGo, kGo), 0.0f);
}

TEST(MostSimilar, RanksFiltersAndCaps)
{
    const std::vector<KanjiComponents> pool{kTai, kInu, kGo, kSatoru, kShina, kTada, kIchi, kJuu};
    const auto similar = mostSimilarKanji(kTai, pool, 3, 0.25f);
    // 犬 is the only strong neighbour of 太; nothing else shares its parts.
    ASSERT_EQ(similar.size(), 1u);
    EXPECT_EQ(similar[0].codepoint, 0x72ACu);
    EXPECT_NEAR(similar[0].score, 1.0f, 1e-4f);
}

TEST(MostSimilar, DeterministicOnTies)
{
    // Two identical candidates under different codepoints: order must be
    // by codepoint, so two generator runs emit identical packs.
    const KanjiComponents twinHigh{0x9999, {"大", "丶"}, 4};
    const KanjiComponents twinLow{0x1111, {"大", "丶"}, 4};
    const auto similar = mostSimilarKanji(kTai, {twinHigh, twinLow}, 5, 0.1f);
    ASSERT_EQ(similar.size(), 2u);
    EXPECT_EQ(similar[0].codepoint, 0x1111u);
    EXPECT_EQ(similar[1].codepoint, 0x9999u);
}
} // anonymous namespace
