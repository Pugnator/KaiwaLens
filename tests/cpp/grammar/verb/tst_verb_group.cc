#include "gtest/gtest.h"
#include "nihongo/grammar/verb.hpp"
#include <string>

namespace
{
  TEST(GrammarVerb, Godan)
  {
    std::vector<std::u32string> godanList =
        {
            U"書く",
            U"泳ぐ",
            U"話す",
            U"待つ",
            U"死ぬ",
            U"遊ぶ",
            U"休む",
            U"帰る",
            U"言う",
        };
    for (const auto &verb : godanList)
    {
      Morphology::VLemma test(verb);
      EXPECT_TRUE(test.isGodan());
    }
  }

  TEST(GrammarVerb, Ichidan)
  {
    std::vector<std::u32string> ichidanList =
        {
            U"見る",
            U"借りる",
            U"降りる",
            U"起きる",
            U"出る",
            U"食べる"};

    for (const auto &verb : ichidanList)
    {
      Morphology::VLemma test(verb);
      EXPECT_TRUE(test.isIchidan());
    }
  }

  TEST(GrammarVerb, Irregular)
  {
    std::vector<std::u32string> erregulars =
        {
            U"する",
            U"来る",
            U"降りる",
            U"起きる",
            U"出る",
            U"食べる"};

    for (const auto &verb : erregulars)
    {
      Morphology::VLemma test(verb);
      EXPECT_TRUE(test.isIrregular());
    }
  }
} // namespace