#include <string>
#include <nihongo/kana_proc.hpp>
#include "gtest/gtest.h"

using namespace KanaProc;

namespace
{
  TEST(Kana, isEndsWithA)
  {
    const char32_t test1 = U'さ';
    EXPECT_TRUE(isEndsWithA(test1));
    const char32_t test2 = U'ん';
    EXPECT_FALSE(isEndsWithA(test2));
    const char32_t test３ = U'雨';
    EXPECT_FALSE(isEndsWithA(test３));
  }

  TEST(Kana, isEndsWithI)
  {
    const char32_t test1 = U'き';
    EXPECT_TRUE(isEndsWithI(test1));
    const char32_t test2 = U'ん';
    EXPECT_FALSE(isEndsWithI(test2));
    const char32_t test３ = U'雨';
    EXPECT_FALSE(isEndsWithI(test３));
  }

  TEST(Kana, isEndsWithU)
  {
    const char32_t test1 = U'む';
    EXPECT_TRUE(isEndsWithU(test1));
    const char32_t test2 = U'ん';
    EXPECT_FALSE(isEndsWithU(test2));
    const char32_t test３ = U'雨';
    EXPECT_FALSE(isEndsWithU(test３));
  }

  TEST(Kana, isEndsWithE)
  {
    const char32_t test1 = U'ね';
    EXPECT_TRUE(isEndsWithE(test1));
    const char32_t test2 = U'ん';
    EXPECT_FALSE(isEndsWithE(test2));
    const char32_t test３ = U'雨';
    EXPECT_FALSE(isEndsWithE(test３));
  }

  TEST(Kana, isEndsWithO)
  {
    const char32_t test1 = U'を';
    EXPECT_TRUE(isEndsWithO(test1));
    const char32_t test2 = U'ん';
    EXPECT_FALSE(isEndsWithO(test2));
    const char32_t test３ = U'雨';
    EXPECT_FALSE(isEndsWithO(test３));
  }
}