#pragma once
#include <map>
#include <unordered_map>
#include <string_view>
#include <locale>
#include <codecvt>
#include <charconv>
#include <cstdint>

#define _U32(X) UnicodeConvert::toUTF32(X)
#define _U16(X) UnicodeConvert::toUTF16(X)
#define _U8(X) UnicodeConvert::toUTF8(X)

namespace UnicodeConvert
{
  std::string unicodeLiteral(const char32_t literal);
  std::string map2utf8(const uint32_t val);

  template <typename T>
  std::string toUTF8(const std::basic_string<T, std::char_traits<T>, std::allocator<T>> &source);

  std::string toUTF16(const std::u32string &source);

  template <typename T>
  void fromUTF8(const std::string &source, std::basic_string<T, std::char_traits<T>, std::allocator<T>> &result);

  std::u32string toUTF32(const std::string &source);
  std::string fromUTF32(const std::u32string &source);

  template <typename T>
  std::string toUTF8(const std::basic_string<T> &source)
  {
    if (source.empty())
    {
      return std::string();
    }

    std::wstring_convert<std::codecvt_utf8<T>, T> convert;
    try
    {
      return convert.to_bytes(source);
    }
    catch (const std::range_error &)
    {
      return std::string();
    }
  }

  template <typename T>
  void fromUTF8(const std::string &source, std::basic_string<T, std::char_traits<T>, std::allocator<T>> &result)
  {
    std::wstring_convert<std::codecvt_utf8_utf16<T>, T> convertor;
    try
    {
      result = convertor.from_bytes(source);
    }
    catch (const std::range_error &)
    {
      result = std::basic_string<T, std::char_traits<T>, std::allocator<T>>();
    }
  }
}