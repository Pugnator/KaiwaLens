#include <string>
#include <nihongo/kana_proc.hpp>
#include "gtest/gtest.h"

using namespace KanaProc;

namespace
{
  TEST(Kana, IsJCommonKanji)
  {
    const char32_t test1 = U'雨';
    EXPECT_TRUE(isJCommonKanji(test1));
    const char32_t test2 = U'㔥';
    EXPECT_FALSE(isJCommonKanji(test2));
  }

  TEST(Kana, isJRareKanji)
  {
    const char32_t test1 = U'㔥';
    EXPECT_TRUE(isJRareKanji(test1));
    const char32_t test2 = U'雨';
    EXPECT_FALSE(isJRareKanji(test2));
  }

  TEST(Kana, isJKanji)
  {
    const char32_t test1 = U'雨';
    EXPECT_TRUE(isJKanji(test1));
    const char32_t test2 = U'Ё';
    EXPECT_FALSE(isJKanji(test2));
  }

  TEST(Kana, isJKatakana)
  {
    const char32_t test1 = U'カ';
    EXPECT_TRUE(isJKatakana(test1));
    const char32_t test2 = U'か';
    EXPECT_FALSE(isJKatakana(test2));
  }

  TEST(Kana, isJHiragana)
  {
    const char32_t test1 = U'く';
    EXPECT_TRUE(isJHiragana(test1));
    const char32_t test2 = U'ク';
    EXPECT_FALSE(isJHiragana(test2));
  }

  TEST(Kana, isJPunctuation)
  {
    const char32_t test1 = U'、';
    EXPECT_TRUE(isJPunctuation(test1));
    const char32_t test2 = U',';
    EXPECT_FALSE(isJPunctuation(test2));
  }

  TEST(Kana, isCyrillic)
  {
    const char32_t test1 = U'Ё';
    EXPECT_TRUE(isCyrillic(test1));
    const char32_t test2 = U'A';
    EXPECT_FALSE(isCyrillic(test2));
  }

  TEST(Kana, isLatin)
  {
    const char32_t test1 = U'W';
    EXPECT_TRUE(isLatin(test1));
    const char32_t test2 = U'0';
    EXPECT_FALSE(isLatin(test2));
  }
}