/**
 * @file tst_word_similarity.cc
 * @brief Word resemblance (spec 021, US3). Synthetic features, no corpus.
 *
 * Every test here would fail without word_similarity.cc: the header declares
 * the functions and nothing else defines them.
 */
#include "nihongo/word_similarity.hpp"

#include <gtest/gtest.h>

using Nihongo::kanjiOf;
using Nihongo::kindsFromPos;
using Nihongo::mostSimilarWords;
using Nihongo::WordFeatures;
using Nihongo::WordKinds;
using Nihongo::wordSimilarity;

namespace
{
WordFeatures word(uint32_t id, const char *surface, const char *reading,
                  WordKinds kinds = WordKinds().set(Nihongo::KindNoun))
{
    return WordFeatures{id, kanjiOf(surface), reading, kinds};
}
} // namespace

TEST(WordSimilarity, IdentityIsOne)
{
    const auto a =
        word(1, "\xE5\xAD\xA6\xE6\xA0\xA1", "\xE3\x81\x8C\xE3\x81\xA3\xE3\x81\x93\xE3\x81\x86"); // 学校 がっこう
    EXPECT_FLOAT_EQ(wordSimilarity(a, a), 1.0f);
}

TEST(WordSimilarity, IsSymmetric)
{
    const auto a = word(1, "\xE5\xAD\xA6\xE6\xA0\xA1", "\xE3\x81\x8C\xE3\x81\xA3\xE3\x81\x93\xE3\x81\x86"); // 学校
    const auto b = word(2, "\xE5\xAD\xA6\xE7\x94\x9F", "\xE3\x81\x8C\xE3\x81\x8F\xE3\x81\x9B\xE3\x81\x84"); // 学生
    EXPECT_FLOAT_EQ(wordSimilarity(a, b), wordSimilarity(b, a));
}

TEST(WordSimilarity, SharedKanjiBeatsUnrelated)
{
    const auto school = word(1, "\xE5\xAD\xA6\xE6\xA0\xA1", "\xE3\x81\x8C\xE3\x81\xA3\xE3\x81\x93\xE3\x81\x86"); // 学校
    const auto student =
        word(2, "\xE5\xAD\xA6\xE7\x94\x9F", "\xE3\x81\x8C\xE3\x81\x8F\xE3\x81\x9B\xE3\x81\x84");                // 学生
    const auto train = word(3, "\xE9\x9B\xBB\xE8\xBB\x8A", "\xE3\x81\xA7\xE3\x82\x93\xE3\x81\x97\xE3\x82\x83"); // 電車
    EXPECT_GT(wordSimilarity(school, student), wordSimilarity(school, train));
}

TEST(WordSimilarity, SameReadingNoSharedKanjiScoresTheReadingWeight)
{
    // 泣く / 鳴く: no shared kanji, identical reading, both verbs.
    const WordKinds verb = WordKinds().set(Nihongo::KindVerb);
    const auto cry = word(1, "\xE6\xB3\xA3\xE3\x81\x8F", "\xE3\x81\xAA\xE3\x81\x8F", verb);
    const auto chirp = word(2, "\xE9\xB3\xB4\xE3\x81\x8F", "\xE3\x81\xAA\xE3\x81\x8F", verb);
    EXPECT_NEAR(wordSimilarity(cry, chirp), 0.3f + 0.1f, 1e-5f);
}

TEST(WordSimilarity, NothingInCommonIsZero)
{
    const auto a = word(1, "\xE3\x81\x82\xE3\x81\x84", "\xE3\x81\x82\xE3\x81\x84",
                        WordKinds().set(Nihongo::KindNoun)); // kana only
    const auto b = word(2, "\xE3\x81\x8B\xE3\x81\x8D", "\xE3\x81\x8B\xE3\x81\x8D", WordKinds().set(Nihongo::KindVerb));
    EXPECT_FLOAT_EQ(wordSimilarity(a, b), 0.0f);
}

TEST(WordSimilarity, KindsFromPosIsCoarse)
{
    const auto k = kindsFromPos({"Godan verb with 'ru' ending", "transitive verb"});
    EXPECT_TRUE(k.test(Nihongo::KindVerb));
    EXPECT_FALSE(k.test(Nihongo::KindNoun));
    EXPECT_TRUE(kindsFromPos({"noun (common) (futsuumeishi)"}).test(Nihongo::KindNoun));
    EXPECT_TRUE(kindsFromPos({"adverb (fukushi)"}).test(Nihongo::KindAdverb));
    EXPECT_FALSE(kindsFromPos({"adverb (fukushi)"}).test(Nihongo::KindVerb)) << "'adverb' must not read as 'verb'";
    EXPECT_TRUE(kindsFromPos({}).none());
}

TEST(WordSimilarity, MostSimilarRespectsLimitAndFloorAndSkipsSelf)
{
    const auto school = word(1, "\xE5\xAD\xA6\xE6\xA0\xA1", "\xE3\x81\x8C\xE3\x81\xA3\xE3\x81\x93\xE3\x81\x86");
    std::vector<WordFeatures> pool = {
        school,
        word(2, "\xE5\xAD\xA6\xE7\x94\x9F", "\xE3\x81\x8C\xE3\x81\x8F\xE3\x81\x9B\xE3\x81\x84"),             // 学生
        word(3, "\xE6\xA0\xA1\xE9\x95\xB7", "\xE3\x81\x93\xE3\x81\x86\xE3\x81\xA1\xE3\x82\x87\xE3\x81\x86"), // 校長
        word(4, "\xE9\x9B\xBB\xE8\xBB\x8A", "\xE3\x81\xA7\xE3\x82\x93\xE3\x81\x97\xE3\x82\x83"),             // 電車
    };
    const auto top = mostSimilarWords(school, pool, 10, 0.20f);
    ASSERT_FALSE(top.empty());
    for (const auto &s : top)
    {
        EXPECT_NE(s.entryId, 1u) << "the target itself is never a neighbour";
        EXPECT_GE(s.score, 0.20f);
    }
    EXPECT_EQ(mostSimilarWords(school, pool, 1, 0.0f).size(), 1u);
    // 電車 shares nothing but 'noun' with 学校: 0.1, below the floor.
    for (const auto &s : top)
    {
        EXPECT_NE(s.entryId, 4u);
    }
}
