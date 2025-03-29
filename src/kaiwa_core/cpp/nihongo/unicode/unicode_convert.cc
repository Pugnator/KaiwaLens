#include "nihongo/unicode_convert.hpp"
#include <cstdint>
#include "kaiwa_api.hpp"
#include "metrics/profiler.hpp"

namespace UnicodeConvert
{
  std::string unicodeLiteral(const char32_t literal)
  {
    RECORD_CALL();
    std::u32string lit32;
    lit32.push_back(literal);
    return toUTF8(lit32);
  }

  std::string map2utf8(const uint32_t val)
  {
    RECORD_CALL();
    std::wstring_convert<std::codecvt_utf8_utf16<char32_t>, char32_t> converter;
    return converter.to_bytes(static_cast<char32_t>(val));
  }

  KAIWA_API std::string toUTF16(const std::u32string &source)
  {
    RECORD_CALL();
    if (source.empty())
    {
      return std::string();
    }

    std::wstring_convert<std::codecvt_utf8_utf16<char32_t>, char32_t> convert;
    try
    {
      return convert.to_bytes(source);
    }
    catch (const std::range_error &)
    {
      return std::string();
    }
  }

  KAIWA_API std::u32string toUTF32(const std::string &source)
  {
    RECORD_CALL();
    std::u32string result;
    fromUTF8(source, result);
    return result;
  }

  KAIWA_API std::string fromUTF32(const std::u32string &source)
  {
    RECORD_CALL();
    std::wstring_convert<std::codecvt_utf8<char32_t>, char32_t> converter;
    try
    {
      return converter.to_bytes(source.c_str());
    }
    catch (const std::exception &e)
    {
      return std::string();
    }
  }
}
