/**
 * @file tst_constructions.cc
 * @brief Tests for the grammar construction finder (issue #271).
 *
 * Pure Lua-catalogue matching — no dictionary required, so these run
 * everywhere the embedded Lua runtime runs.
 */

#include <gtest/gtest.h>

#include "nihongo/grammar/constructions.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
  using Grammar::ConstructionFinder;
  using Grammar::ConstructionMatch;

  class ConstructionsTest : public ::testing::Test
  {
  protected:
    ConstructionFinder finder;

    const ConstructionMatch *findId(const std::vector<ConstructionMatch> &matches,
                                    const std::string &id) const
    {
      const auto it = std::find_if(matches.begin(), matches.end(),
                                   [&id](const ConstructionMatch &m)
                                   { return m.id == id; });
      return it == matches.end() ? nullptr : &(*it);
    }
  };

  TEST_F(ConstructionsTest, RecognizesCoreConstructions)
  {
    struct Case
    {
      const char *text;
      const char *expectedId;
      const char *expectedSurface;
    };

    const std::vector<Case> cases = {
        {"行かなければならない", "obligation", "なければならない"},
        {"食べてしまった", "completive", "てしまった"},
        {"読んじゃった", "completive", "じゃった"},
        {"日本に行ったことがある", "experience", "たことがある"},
        {"泳げるようになった", "change-of-state", "ようになった"},
        {"入ってもいいですか", "permission", "てもいいです"},
        {"読んでおいてください", "preparatory", "でおいて"},
        {"雨が降るかもしれない", "conjecture", "かもしれない"},
        {"帰ったほうがいい", "recommendation", "たほうがいい"},
        {"漢字を書くことができる", "ability", "ことができる"},
        {"明日は晴れるでしょう", "conjecture-copula", "でしょう"},
        {"一緒に行きませんか", "invitation", "ませんか"},
        {"朝ご飯を食べずに出かけた", "without-doing", "ずに"},
        {"行くかどうか分からない", "whether", "かどうか"},
        {"買ったばかりだ", "just-did", "たばかり"},
        // N3-N2 additions
        {"行くべきだ", "obligation-soft", "べきだ"},
        {"食べすぎる", "excess", "すぎる"},
        {"忘れがちだ", "tendency", "がちだ"},
        {"寝ているうちに", "during", "うちに"},
        {"行かざるを得ない", "unavoidable", "ざるを得ない"},
    };

    for (const auto &testCase : cases)
    {
      SCOPED_TRACE(testCase.text);
      const auto matches = finder.find(testCase.text);
      const auto *match = findId(matches, testCase.expectedId);
      ASSERT_NE(match, nullptr) << "construction not found";
      EXPECT_EQ(match->surface, testCase.expectedSurface);
      EXPECT_FALSE(match->name.empty());
      EXPECT_FALSE(match->meaning.empty());
      EXPECT_LT(match->from, match->to);
    }
  }

  TEST_F(ConstructionsTest, LongestVariantWins)
  {
    // なくてもいい contains てもいい; the longer (no-obligation) pattern must
    // win and the shorter (permission) must not also fire on the same span.
    const auto matches = finder.find("行かなくてもいい");
    ASSERT_NE(findId(matches, "no-obligation"), nullptr);
    EXPECT_EQ(findId(matches, "permission"), nullptr);
  }

  TEST_F(ConstructionsTest, ExperienceBeatsHabitual)
  {
    // たことがある (experience) embeds ことがある (habitual); the longer
    // match must win.
    const auto matches = finder.find("見たことがある");
    ASSERT_NE(findId(matches, "experience"), nullptr);
    EXPECT_EQ(findId(matches, "habitual"), nullptr);
  }

  TEST_F(ConstructionsTest, ReportsCodepointOffsets)
  {
    // 行かなければならない: なければならない starts after 行か (2 codepoints).
    const auto matches = finder.find("行かなければならない");
    const auto *match = findId(matches, "obligation");
    ASSERT_NE(match, nullptr);
    EXPECT_EQ(match->from, 2u);
    EXPECT_EQ(match->to, 10u);
  }

  TEST_F(ConstructionsTest, MultipleConstructionsInOneSentence)
  {
    const auto matches = finder.find("食べてみたが、買ってしまったかもしれない");
    EXPECT_NE(findId(matches, "completive"), nullptr);
    EXPECT_NE(findId(matches, "conjecture"), nullptr);
  }

  TEST_F(ConstructionsTest, NoFalsePositivesOnPlainText)
  {
    EXPECT_TRUE(finder.find("私は学生です").empty());
    EXPECT_TRUE(finder.find("東京都に住んでいます").empty());
    EXPECT_TRUE(finder.find("").empty());
    EXPECT_TRUE(finder.find("hello world").empty());
  }
} // anonymous namespace
