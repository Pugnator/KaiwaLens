/**
 * @file tst_kotoba_sentence.cc
 * @brief Sentence Builder round generation and validation tests (#351).
 *
 * Pure-module tests: strings in, rounds out, no DB. The engine half
 * (Tatoeba sampling, JLPT filter) is exercised by the app.
 */

#include <nihongo/kotoba_sentence.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>
#include <set>

using Kotoba::Sentence::arrangementIsCorrect;
using Kotoba::Sentence::buildRound;
using Kotoba::Sentence::Round;

namespace
{
/// 私は毎日日本語を勉強します。 tokenized the way the max-match tokenizer does.
const std::string kSentence = "私は毎日日本語を勉強します。";
const std::vector<std::string> kTokens = {"私", "は", "毎日", "日本語", "を", "勉強", "し", "ます", "。"};
const std::string kTranslation = "I study Japanese every day.";

/// The order that rebuilds the original from a round's (shuffled) tiles.
std::vector<int> correctOrder(const Round &r, const std::vector<std::string> &originalTiles)
{
    std::vector<int> order;
    std::vector<bool> taken(r.tiles.size(), false);
    for (const auto &want : originalTiles)
    {
        for (std::size_t i = 0; i < r.tiles.size(); ++i)
        {
            if (!taken[i] && r.tiles[i] == want)
            {
                taken[i] = true;
                order.push_back(static_cast<int>(i));
                break;
            }
        }
    }
    return order;
}
} // namespace

TEST(KotobaSentence, BuildsARoundAndStripsTrailingPunctuation)
{
    const auto r = buildRound(kSentence, kTranslation, kTokens, 42, 1);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->sentence, kSentence);
    EXPECT_EQ(r->translation, kTranslation);
    EXPECT_EQ(r->trailing, "。");
    EXPECT_EQ(r->tiles.size(), kTokens.size() - 1); // 。 is not a tile
    EXPECT_EQ(r->tatoebaId, 42u);

    // Same multiset of tiles, different visible order.
    auto sortedTiles = r->tiles;
    std::sort(sortedTiles.begin(), sortedTiles.end());
    auto sortedTokens = std::vector<std::string>(kTokens.begin(), kTokens.end() - 1);
    std::sort(sortedTokens.begin(), sortedTokens.end());
    EXPECT_EQ(sortedTiles, sortedTokens);
    EXPECT_NE(r->tiles, std::vector<std::string>(kTokens.begin(), kTokens.end() - 1));
}

TEST(KotobaSentence, DeterministicUnderSeed)
{
    const auto a = buildRound(kSentence, kTranslation, kTokens, 42, 7);
    const auto b = buildRound(kSentence, kTranslation, kTokens, 42, 7); //-V656
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_EQ(a->tiles, b->tiles);
}

TEST(KotobaSentence, CorrectOrderWins)
{
    const auto r = buildRound(kSentence, kTranslation, kTokens, 42, 1);
    ASSERT_TRUE(r.has_value());
    const auto order = correctOrder(*r, {kTokens.begin(), kTokens.end() - 1});
    ASSERT_EQ(order.size(), r->tiles.size());
    EXPECT_TRUE(arrangementIsCorrect(*r, order));
}

TEST(KotobaSentence, ShuffledDisplayOrderLoses)
{
    // The identity order over the SHUFFLED tiles is, by construction, not
    // the original sentence — buildRound re-draws until it differs.
    const auto r = buildRound(kSentence, kTranslation, kTokens, 42, 1);
    ASSERT_TRUE(r.has_value());
    std::vector<int> identity(r->tiles.size());
    std::iota(identity.begin(), identity.end(), 0);
    EXPECT_FALSE(arrangementIsCorrect(*r, identity));
}

TEST(KotobaSentence, DuplicateTilesAreInterchangeable)
{
    // 彼は日本人で、彼女は日本人です — two は, two 日本人: swapping the
    // duplicates must still win, because the rebuilt string is identical.
    const std::vector<std::string> tokens = {"彼", "は", "日本人", "で", "、", "彼女", "は", "日本人", "です"};
    const std::string sentence = "彼は日本人で、彼女は日本人です";
    const auto r = buildRound(sentence, "He is Japanese, and she is Japanese.", tokens, 1, 3);
    ASSERT_TRUE(r.has_value());

    auto order = correctOrder(*r, tokens);
    ASSERT_TRUE(arrangementIsCorrect(*r, order));

    // Swap the two tray positions holding は.
    std::vector<int> haPositions;
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        if (r->tiles[static_cast<std::size_t>(order[i])] == "は")
        {
            haPositions.push_back(static_cast<int>(i));
        }
    }
    ASSERT_EQ(haPositions.size(), 2u);
    std::swap(order[static_cast<std::size_t>(haPositions[0])], order[static_cast<std::size_t>(haPositions[1])]);
    EXPECT_TRUE(arrangementIsCorrect(*r, order));
}

TEST(KotobaSentence, ReusedOrMissingIndicesLose)
{
    const auto r = buildRound(kSentence, kTranslation, kTokens, 42, 1);
    ASSERT_TRUE(r.has_value());
    auto order = correctOrder(*r, {kTokens.begin(), kTokens.end() - 1});

    auto tooShort = order;
    tooShort.pop_back();
    EXPECT_FALSE(arrangementIsCorrect(*r, tooShort));

    auto duplicated = order;
    duplicated.back() = duplicated.front(); // same tile twice
    EXPECT_FALSE(arrangementIsCorrect(*r, duplicated));

    auto outOfRange = order;
    outOfRange.back() = static_cast<int>(r->tiles.size());
    EXPECT_FALSE(arrangementIsCorrect(*r, outOfRange));
}

TEST(KotobaSentence, MidSentencePunctuationStaysATile)
{
    // え？そうですか。 — the mid-sentence ？ is grammar, only the final 。 goes.
    const std::vector<std::string> tokens = {"え", "？", "そう", "です", "か", "。"};
    const auto r = buildRound("え？そうですか。", "Huh? Is that so?", tokens, 1, 1);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->trailing, "。");
    EXPECT_EQ(r->tiles.size(), 5u);
    EXPECT_NE(std::find(r->tiles.begin(), r->tiles.end(), "？"), r->tiles.end());
}

TEST(KotobaSentence, RefusesOutOfBoundsTileCounts)
{
    // Too few content tiles (3 after the 。 strip).
    EXPECT_FALSE(buildRound("私は学生。", "t", {"私", "は", "学生", "。"}, 1, 1).has_value());

    // Too many.
    std::vector<std::string> many;
    std::string sentence;
    for (int i = 0; i < 13; ++i)
    {
        many.push_back(i % 2 == 0 ? "あ" : "い");
        sentence += many.back();
    }
    EXPECT_FALSE(buildRound(sentence, "t", many, 1, 1).has_value());
}

TEST(KotobaSentence, RefusesTokensThatDoNotRebuildTheSentence)
{
    // Concatenation invariant violated — must refuse, never paper over.
    EXPECT_FALSE(buildRound(kSentence, kTranslation, {"私", "は", "毎日", "勉強"}, 1, 1).has_value());
}

TEST(KotobaSentence, RefusesAllIdenticalTiles)
{
    // Every arrangement equivalent -> not a puzzle.
    const std::vector<std::string> tokens = {"ね", "ね", "ね", "ね"};
    EXPECT_FALSE(buildRound("ねねねね", "t", tokens, 1, 1).has_value());
}

TEST(KotobaSentence, ShuffleNeverOpensSolvedAcrossSeeds)
{
    const std::vector<std::string> original(kTokens.begin(), kTokens.end() - 1);
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const auto r = buildRound(kSentence, kTranslation, kTokens, 42, seed);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        EXPECT_NE(r->tiles, original) << "seed " << seed;
    }
}
