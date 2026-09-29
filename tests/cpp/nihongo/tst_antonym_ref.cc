/**
 * @file tst_antonym_ref.cc
 * @brief JMdict's reference-cell parser, which the word card's opposites and
 *        cross-references read through (spec 021, T004).
 *
 * Synthetic cells only. Moved from the game's antonym tests when Kotoba
 * Battle left (spec 029); the round's own tests went with the game.
 */
#include "nihongo/antonym_ref.hh"

#include <gtest/gtest.h>

using Nihongo::Antonym::parseReferenceCell;

TEST(AntonymRef, WordWithSenseIndex)
{
    const auto refs = parseReferenceCell("\xE3\x82\xA4\xE3\x83\xB3\xE3\x83\x8A\xE3\x83\xBC\xE3\x83\xBB"
                                         "1"); // インナー・1
    ASSERT_EQ(refs.size(), 1u);
    EXPECT_EQ(refs[0].word, "\xE3\x82\xA4\xE3\x83\xB3\xE3\x83\x8A\xE3\x83\xBC");
    ASSERT_TRUE(refs[0].sense.has_value());
    EXPECT_EQ(*refs[0].sense, 1);
}

TEST(AntonymRef, WordWithoutSense)
{
    const auto refs = parseReferenceCell("\xE3\x83\x80\xE3\x82\xA6\xE3\x83\xB3"); // ダウン
    ASSERT_EQ(refs.size(), 1u);
    EXPECT_EQ(refs[0].word, "\xE3\x83\x80\xE3\x82\xA6\xE3\x83\xB3");
    EXPECT_FALSE(refs[0].sense.has_value());
}

TEST(AntonymRef, NewlineJoinedCellYieldsEach)
{
    const auto refs = parseReferenceCell("\xE5\x96\x84\n\xE6\x82\xAA\xE3\x83\xBB"
                                         "2"); // 善 \n 悪・2
    ASSERT_EQ(refs.size(), 2u);
    EXPECT_EQ(refs[0].word, "\xE5\x96\x84");
    EXPECT_FALSE(refs[0].sense.has_value());
    EXPECT_EQ(refs[1].word, "\xE6\x82\xAA");
    EXPECT_EQ(refs[1].sense.value_or(0), 2);
}

TEST(AntonymRef, EmptyCellIsEmpty)
{
    EXPECT_TRUE(parseReferenceCell("").empty());
    EXPECT_TRUE(parseReferenceCell("\n").empty());
}
