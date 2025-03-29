#include "kana_proc.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include <algorithm>

namespace KanaProc
{
  std::u32string toKiriji(const std::u32string &input)
  {
    RECORD_CALL();
    if (input.empty())
    {
      LOG_DEBUG("Input is empty");
      return std::u32string();
    }

    std::u32string result = handleYouonKiriji(input);

    auto vowelsSubstitution = mergeMaps(kirijiKatakanaVowels, kirijiHiraganaVowels);
    auto consonantPhonemesSubstitution = mergeMaps(kirijiKatakanaConsonantPhonemes, kirijiHiraganaConsonantPhonemes);
    auto komojiSubstitution = mergeMaps(kirijiKatakanaKomoji, kirijiHiraganaKomoji);

    for (size_t pos = 0; pos < result.size(); ++pos)
    {
      // check for uvular n
      if (pos < result.size() && result[pos] == U'ん')
      {
        result.replace(pos, 1, U"н");

        if (pos + 1 < result.size())
        {
          char32_t nextChar = result[pos + 1];

          if (isEndsWithA(nextChar))
          {
            result.replace(pos + 1, 1, U"ъа");
          }
          else if (isEndsWithI(nextChar))
          {
            result.replace(pos + 1, 1, U"ъи");
          }
          else if (isEndsWithU(nextChar))
          {
            result.replace(pos + 1, 1, U"ъу");
          }
          else if (isEndsWithE(nextChar))
          {
            result.replace(pos + 1, 1, U"ъэ");
          }
          else if (isEndsWithO(nextChar))
          {
            result.replace(pos + 1, 1, U"ъо");
          }
          pos++;
        }
      }

      if (isJPunctuation(result[pos]) || isLatinPunctuation(result[pos]))
      {
        continue;
      }

      std::u32string match = result.substr(pos, 1);
      auto consonantPhonemesReplacement = consonantPhonemesSubstitution.find(match);
      if (consonantPhonemesReplacement != consonantPhonemesSubstitution.end())
      {
        result.replace(pos, 1, consonantPhonemesReplacement->second);
        ++pos; // Skip the next character
      }
      else
      {
        auto vowelsReplacement = vowelsSubstitution.find(match);
        if (vowelsReplacement != vowelsSubstitution.end())
        {
          result.replace(pos, vowelsReplacement->second.size(), vowelsReplacement->second);
        }
        auto komojiReplacement = komojiSubstitution.find(match);
        if (komojiReplacement != komojiSubstitution.end())
        {
          result.replace(pos, komojiReplacement->second.size(), komojiReplacement->second);
        }
      }
    }

    return addChouonPolivanov(addSokuonToRomajiKiriji(result));
  }

  std::u32string fromKiriji(const std::u32string &input, KanaType kana)
  {
    RECORD_CALL();
    if (input.empty())
    {
      LOG_DEBUG("Input is empty");
      return std::u32string();
    }

    if (!isCyrillic(input.at(0)))
    {
      LOG_DEBUG("Input is not cyrillic, returning input as is:\n'{}'\n", _U8(input));
      return input;
    }

    auto youonSubstitution = kana == KanaType::Katakana ? kirijiKatakanaYouon : kirijiHiraganaYouon;
    auto vowelsSubstitution = kana == KanaType::Katakana ? kirijiKatakanaVowels : kirijiHiraganaVowels;
    auto consonantPhonemesSubstitution = kana == KanaType::Katakana ? kirijiKatakanaConsonantPhonemes : kirijiHiraganaConsonantPhonemes;

    std::u32string result = input;
    std::transform(result.begin(), result.end(), result.begin(),
                   [](char32_t c)
                   { return std::tolower(c); });

    for (size_t pos = 0; pos < result.size(); ++pos)
    {
      for (const auto &pair : youonSubstitution)
      {
        std::u32string match = result.substr(pos, pair.second.size());
        if (pair.second == match)
        {
          result.replace(pos, match.size(), 1, pair.first.first);
          result.insert(pos + 1, 1, pair.first.second);
          break;
        }
      }
    }

    for (size_t pos = 0; pos < result.size(); ++pos)
    {
      // Double check if we check against the 2-character match
      for (const auto &pair : consonantPhonemesSubstitution)
      {
        std::u32string match = result.substr(pos, pair.second.size());
        if (pair.second == match)
        {
          result.replace(pos, match.size(), pair.first);
          break;
        }
      }
    }

    for (size_t pos = 0; pos < result.size(); pos++)
    {
      // Double check if we check against the 1-character match
      for (const auto &pair : vowelsSubstitution)
      {
        if (pair.second == result.substr(pos, 1))
        {
          result.replace(pos, 1, pair.first);
          break;
        }
      }
    }

    return kana == KanaType::Katakana ? addChouonKatakana(addSokuonToKatakana(result)) : addChouonHiragana(addSokuonToHiragana(result));
  }

  std::string fromKiriji(const std::string &input, KanaType kana)
  {
    RECORD_CALL();
    std::string result = _U8(fromKiriji(_U32(input), kana));
    LOG_DEBUG("Transliterate from kiriji to '{}':\n'{}'\n'{}'\n", kana == KanaType::Hiragana ? "hiragana" : "katakana", input, result);
    return result;
  }

  std::string toKiriji(const std::string &input)
  {
    RECORD_CALL();
    std::string result = _U8(toKiriji(_U32(input)));
    LOG_DEBUG("Transliterate to kiriji:\n'{}'\n'{}'\n", input, result);
    return result;
  }

  KAIWA_API std::u32string toKiriji(const char32_t *input)
  {
    RECORD_CALL();
    const std::u32string str(input);
    return toKiriji(str);
  }
}