#include <gtest/gtest.h>

#include "nihongo/unicode_convert.hpp"

namespace
{
  TEST(UnicodeConvert, Utf8RoundTrip)
  {
    const std::string utf8 = "こんにちは世界";
    const std::u32string expected = U"こんにちは世界";

    auto utf32 = UnicodeConvert::toUTF32(utf8);
    ASSERT_EQ(utf32, expected);

    auto roundTrip = UnicodeConvert::fromUTF32(utf32);
    EXPECT_EQ(roundTrip, utf8);
  }

  TEST(UnicodeConvert, TemplateToUTF8FromUTF16)
  {
    std::u16string utf16 = u"さようなら";
    auto utf8 = UnicodeConvert::toUTF8(utf16);
    EXPECT_EQ(utf8, std::string("さようなら"));
  }

  TEST(UnicodeConvert, TemplateFromUTF8ToUTF32)
  {
    const std::string utf8 = "ありがと";
    std::u32string converted;
    UnicodeConvert::fromUTF8(utf8, converted);
    EXPECT_EQ(converted, std::u32string(U"ありがと"));
  }

  TEST(UnicodeConvert, RejectsInvalidUtf8)
  {
    const std::string invalid = std::string("\xF0\x28\x8C\x28", 4);
    auto utf32 = UnicodeConvert::toUTF32(invalid);
    EXPECT_TRUE(utf32.empty());
  }
}
