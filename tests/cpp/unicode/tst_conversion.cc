#include "gtest/gtest.h"
#include "nihongo/unicode_convert.hpp"

using namespace UnicodeConvert;

namespace
{  
  TEST(Unicode, map2utf8)
  {
    const uint32_t character = 0x96E8;
    const std::string expected("雨");
    EXPECT_EQ(map2utf8(character), expected);
  }

  TEST(Unicode, unicodeLiteral)
  {
    const char32_t character = U'雨';
    const std::string expected("雨");
    EXPECT_EQ(unicodeLiteral(character), expected);
  }

  TEST(Unicode, toUTF32)
  {
    const std::string str("雨");
    const std::u32string expected(U"雨");
    EXPECT_EQ(toUTF32(str), expected);

    const std::string str2("test-123-雨");
    const std::u32string expected2(U"test-123-雨");
    EXPECT_EQ(toUTF32(str2), expected2);

    const std::wstring str3(L"test-123-雨");
    const std::u32string expected3(U"test-123-雨");
    EXPECT_THROW({
      try
      {
        toUTF32(str3);
      }
      catch (const std::runtime_error &e)
      {
        EXPECT_STREQ("No convertor available", e.what());
        throw;
      }
    }, std::runtime_error);
  }

  TEST(Unicode, fromUTF32)
  {
    const std::u32string str(U"test-123-雨");
    const std::string expected("test-123-雨");
    EXPECT_EQ(fromUTF32(str), expected);
  }

  TEST(Unicode, toUTF8)
  {
    const std::u32string str(U"test-123-雨");
    const std::string expected("test-123-雨");
    EXPECT_EQ(toUTF8(str), expected);
  }
}