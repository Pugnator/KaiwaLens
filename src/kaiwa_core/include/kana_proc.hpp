#pragma once
#include <vector>
#include <unordered_map>
#include <string>
#include <string_view>
#include "kaiwa_api.hpp"
#include <util/string_hash.hpp>

namespace KanaProc
{
  enum class RomanizationType
  {
    Hepburn,
    KunreiShiki,
    NihonShiki,
    Waapuro
  };

  enum class KanaType
  {
    Hiragana,
    Katakana
  };

  struct PairHash
  {
    template <class T1, class T2>
    std::size_t operator()(const std::pair<T1, T2> &p) const
    {
      auto h1 = std::hash<T1>{}(p.first);
      auto h2 = std::hash<T2>{}(p.second);
      return h1 ^ (h2 << 1);
    }
  };

  using substitution_map = std::unordered_map<std::u32string, std::u32string, U32StringHash, std::equal_to<>>;
  using pair_substitution_map = std::unordered_map<std::pair<char32_t, char32_t>, std::u32string, PairHash>;

  /*Literals helper methods*/
  KAIWA_API bool isJCommonKanji(const char32_t character);
  KAIWA_API bool isJRareKanji(const char32_t character);
  KAIWA_API bool isJKanji(const char32_t character);
  KAIWA_API bool isJKatakana(const char32_t character);
  KAIWA_API bool isJHiragana(const char32_t character);
  KAIWA_API bool isKomoji(const char32_t character);
  KAIWA_API bool isLatinPunctuation(const char32_t character);
  KAIWA_API bool isJPunctuation(const char32_t character);
  KAIWA_API bool isCyrillic(const char32_t character);
  KAIWA_API bool isLatin(const char32_t character);
  KAIWA_API bool isEndsWithA(const char32_t character);
  KAIWA_API bool isEndsWithI(const char32_t character);
  KAIWA_API bool isEndsWithU(const char32_t character);
  KAIWA_API bool isEndsWithE(const char32_t character);
  KAIWA_API bool isEndsWithO(const char32_t character);

  /*Cross Transliteration methods*/
  KAIWA_API std::u32string toRomaji(const std::u32string &input, RomanizationType type = RomanizationType::Hepburn);
  KAIWA_API std::u32string toRomaji(const char32_t *input, RomanizationType type = RomanizationType::Hepburn);
  KAIWA_API std::string toRomaji(const std::string &input, RomanizationType type = RomanizationType::Hepburn);
  KAIWA_API std::u32string fromRomaji(const std::u32string &input, KanaType kana = KanaType::Hiragana);
  KAIWA_API std::string fromRomaji(const std::string &input, KanaType kana = KanaType::Hiragana);

  KAIWA_API std::u32string toKiriji(const std::u32string &input);
  KAIWA_API std::u32string toKiriji(const char32_t *input);
  KAIWA_API std::string toKiriji(const std::string &input);
  KAIWA_API std::u32string fromKiriji(const std::u32string &input, KanaType kana = KanaType::Hiragana);
  KAIWA_API std::string fromKiriji(const std::string &input, KanaType kana = KanaType::Hiragana);

  KAIWA_API std::string katakanaToHiragana(const std::string &katakana);
  KAIWA_API std::string hiraganaToKatakana(const std::string &hiragana);
  KAIWA_API char32_t katakanaToHiragana(char32_t katakana);
  KAIWA_API char32_t hiraganaToKatakana(char32_t hiragana);

  KAIWA_API std::u32string addSokuonToHiragana(const std::u32string &input);
  KAIWA_API std::u32string addSokuonToKatakana(const std::u32string &input);
  KAIWA_API std::u32string addSokuonToRomajiKiriji(std::u32string_view input);
  KAIWA_API std::u32string addChouonHepburn(const std::u32string &input);
  KAIWA_API std::u32string addChouonPolivanov(const std::u32string &input);

  KAIWA_API std::u32string addChouonHiragana(const std::u32string &input);
  KAIWA_API std::u32string addChouonKatakana(const std::u32string &input);

  KAIWA_API std::u32string handleYouonRomaji(const std::u32string &input);
  KAIWA_API std::u32string handleYouonKiriji(const std::u32string &input);

  KAIWA_API std::u32string replaceIrregularChouon(const std::u32string &input);

  KAIWA_API std::string generateKanaString(unsigned len, float hiraganaPercentage = 0.5f);
  KAIWA_API std::string generateKanaString(unsigned len, float hiraganaPercentage, float difficulty);
  KAIWA_API std::string generateRomajiString(unsigned len);
  KAIWA_API std::string generateKirijiString(unsigned len);

  substitution_map mergeMaps(const substitution_map &map1, const substitution_map &map2);
  pair_substitution_map mergeMaps(const pair_substitution_map &map1, const pair_substitution_map &map2);

  //////////////////////////////////// MAPS /////////////////////////////////////////////

  extern const substitution_map romajiCapital;
  extern const substitution_map romajiKatakanaVowels;
  extern const substitution_map romajiKatakanaKomoji;
  extern const substitution_map romajiKatakanaConsonantPhonemes;
  extern const substitution_map romajiHiraganaVowels;
  extern const substitution_map romajiHiraganaKomoji;
  extern const substitution_map romajiHiraganaConsonantPhonemes;

  extern const substitution_map kirijiHiraganaKomoji;
  extern const substitution_map kirijiKatakanaKomoji;
  extern const substitution_map kirijiHiraganaVowels;
  extern const substitution_map kirijiKatakanaVowels;
  extern const substitution_map kirijiHiraganaConsonantPhonemes;
  extern const substitution_map kirijiKatakanaConsonantPhonemes;

  extern const pair_substitution_map romajiKatakanaYouon;
  extern const pair_substitution_map romajiHiraganaYouon;
  extern const pair_substitution_map kirijiKatakanaYouon;
  extern const pair_substitution_map kirijiHiraganaYouon;

  extern const substitution_map katakanaTokushuon;
}
