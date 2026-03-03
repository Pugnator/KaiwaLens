#include <algorithm>

#include "kana_proc.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace
{
  constexpr char32_t toLowerRomajiChar(char32_t c) noexcept
  {
    if (c >= U'A' && c <= U'Z')
    {
      return static_cast<char32_t>(c + (U'a' - U'A'));
    }

    switch (c)
    {
    case U'Ā':
      return U'ā';
    case U'Ē':
      return U'ē';
    case U'Ī':
      return U'ī';
    case U'Ō':
      return U'ō';
    case U'Ū':
      return U'ū';
    default:
      break;
    }

    return c;
  }

  void normalizeRomaji(std::u32string &text)
  {
    for (auto &ch : text)
    {
      ch = toLowerRomajiChar(ch);
    }
  }

  std::u32string disambiguateNVowel(char32_t nextChar)
  {
    switch (nextChar)
    {
    case U'\u3042': case U'\u30A2': return U"'a";
    case U'\u3044': case U'\u30A4': return U"'i";
    case U'\u3046': case U'\u30A6': return U"'u";
    case U'\u3048': case U'\u30A8': return U"'e";
    case U'\u304A': case U'\u30AA': return U"'o";
    default: return std::u32string();
    }
  }

  void processUvularNRomaji(std::u32string &result, size_t &pos)
  {
    result.replace(pos, 1, 1, U'n');

    if (pos + 1 >= result.size())
      return;

    if (const std::u32string replacement = disambiguateNVowel(result[pos + 1]);
        !replacement.empty())
      result.replace(pos + 1, 1, replacement);

    pos++;
  }
} // namespace

namespace KanaProc
{
  std::u32string fromRomaji(const std::u32string &input, KanaType kana)
  {
    RECORD_CALL();
    if (input.empty())
    {
      LOG_DEBUG("Input is empty");
      return std::u32string();
    }

    auto consonantPhonemesSubstitution = kana == KanaType::Katakana ? romajiKatakanaConsonantPhonemes : romajiHiraganaConsonantPhonemes;
    auto youonSubstitution = kana == KanaType::Katakana ? romajiKatakanaYouon : romajiHiraganaYouon;
    auto vowelsSubstitution = kana == KanaType::Katakana ? romajiKatakanaVowels : romajiHiraganaVowels;
    std::u32string result = input;
    normalizeRomaji(result);

    result = (kana == KanaType::Katakana) ? addChouonKatakana(result) : addChouonHiragana(result);
    // Search for 3-character matches
    for (size_t pos = 0; pos < result.size(); ++pos)
    {
      for (const auto &[charPair, kana] : youonSubstitution)
      {
        std::u32string match = result.substr(pos, kana.size());
        if (kana == match)
        {
          result.replace(pos, match.size(), 1, charPair.first);
          result.insert(pos + 1, 1, charPair.second);
          break;
        }
      }
    }

    // Search for 2-character matches
    for (size_t pos = 0; pos < result.size(); ++pos)
    {
      // Double check if we check against the 2-character match
      for (const auto &[replacement, kana] : consonantPhonemesSubstitution)
      {
        std::u32string match = result.substr(pos, kana.size());
        if (kana == match)
        {
          result.replace(pos, match.size(), replacement);
          break;
        }
      }
    }

    for (size_t pos = 0; pos < result.size(); pos++)
    {
      // Double check if we check against the 1-character match
      for (const auto &[replacement, kana] : vowelsSubstitution)
      {
        if (kana == result.substr(pos, 1))
        {
          result.replace(pos, 1, replacement);
          break;
        }
      }
    }

    // Place chouon
    result = kana == KanaType::Katakana ? addChouonKatakana(result) : addChouonHiragana(result);
    // Place sokuon
    result = kana == KanaType::Katakana ? addSokuonToKatakana(result) : addSokuonToHiragana(result);
    // Check for irregular chouon like おおきい or えいが
    return replaceIrregularChouon(result);
  }

  std::u32string toRomaji(const std::u32string &input, RomanizationType type)
  {
    RECORD_CALL();
    if (input.empty())
    {
      LOG_DEBUG("Input is empty");
      return std::u32string();
    }

    std::u32string result = handleYouonRomaji(input);

    auto vowelsSubstitution = mergeMaps(romajiKatakanaVowels, romajiHiraganaVowels);
    auto consonantPhonemesSubstitution = mergeMaps(romajiKatakanaConsonantPhonemes, romajiHiraganaConsonantPhonemes);
    auto komojiSubstitution = mergeMaps(romajiKatakanaKomoji, romajiHiraganaKomoji);

    for (size_t pos = 0; pos < result.size(); ++pos)
    {
      // check for uvular n
      if (result[pos] == U'ん')
      {
        processUvularNRomaji(result, pos);
        continue;
      }

      if (isJPunctuation(result[pos]) || isLatinPunctuation(result[pos]))
        continue;

      std::u32string match = result.substr(pos, 1);
      if (auto consonantPhonemesReplacement = consonantPhonemesSubstitution.find(match);
          consonantPhonemesReplacement != consonantPhonemesSubstitution.end())
      {
        result.replace(pos, 1, consonantPhonemesReplacement->second);
        ++pos; // Skip the next character
        continue;
      }

      if (auto vowelsReplacement = vowelsSubstitution.find(match);
          vowelsReplacement != vowelsSubstitution.end())
        result.replace(pos, 1, vowelsReplacement->second);

      auto komojiReplacement = komojiSubstitution.find(match);
      if (komojiReplacement != komojiSubstitution.end())
        result.replace(pos, 1, komojiReplacement->second);
    }

    return addChouonHepburn(addSokuonToRomajiKiriji(result));
  }

  std::string fromRomaji(const std::string &input, KanaType kana)
  {
    RECORD_CALL();
    std::string result = _U8(fromRomaji(_U32(input), kana));
    LOG_DEBUG("Transliterate from romaji to '{}':\n'{}'\n'{}'\n", kana == KanaType::Hiragana ? "hiragana" : "katakana", input, result);
    return result;
  }

  std::string toRomaji(const std::string &input, RomanizationType type)
  {
    RECORD_CALL();
    std::string result = _U8(toRomaji(_U32(input)));
    LOG_DEBUG("Transliterate to romaji:\n'{}'\n'{}'\n", input, result);
    return result;
  }

  std::u32string toRomaji(const char32_t *input, RomanizationType type)
  {
    RECORD_CALL();
    const std::u32string str(input);
    return toRomaji(str);
  }
}