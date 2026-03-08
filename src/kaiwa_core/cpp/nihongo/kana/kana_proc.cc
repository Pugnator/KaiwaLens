#include "kana_proc.hpp"
#include "nihongo/unicode_convert.hpp"
#include "metrics/profiler.hpp"

namespace KanaProc
{
  substitution_map mergeMaps(const substitution_map &map1, const substitution_map &map2)
  {
    auto result = map1;
    result.insert(map2.begin(), map2.end());
    return result;
  }

  pair_substitution_map mergeMaps(const pair_substitution_map &map1, const pair_substitution_map &map2)
  {
    auto result = map1;
    result.insert(map2.begin(), map2.end());
    return result;
  }

  /*
    CJK unified ideographs Extension A - Rare kanji ( 3400 - 4dbf)
    CJK unifed ideographs - Common and uncommon kanji ( 4e00 - 9faf)
    Full-width roman characters and half-width katakana ( ff00 - ffef)
    Katakana ( 30a0 - 30ff)
    Hiragana ( 3040 - 309f)
    Japanese-style punctuation ( 3000 - 303f)
  */

  bool isJCommonKanji(const char32_t character)
  {
    RECORD_CALL();
    return 0x4e00 <= character && 0x9fbf >= character;
  }

  bool isJRareKanji(const char32_t character)
  {
    RECORD_CALL();
    return 0x3400 <= character && 0x4dbf >= character;
  }

  bool isJKanji(const char32_t character)
  {
    RECORD_CALL();
    return isJCommonKanji(character) || isJRareKanji(character);
  }

  bool isJKatakana(const char32_t character)
  {
    RECORD_CALL();
    return 0x30a0 <= character && 0x30ff >= character;
  }

  bool isJHiragana(const char32_t character)
  {
    RECORD_CALL();
    return 0x3040 <= character && 0x309f >= character;
  }

  bool isKomoji(const char32_t character)
  {
    RECORD_CALL();
    auto komoji = mergeMaps(romajiKatakanaKomoji, romajiHiraganaKomoji);
    std::u32string characterString(1, character);
    if (auto result = komoji.find(characterString);
        result != komoji.end())
      return true;

    return false;
  }

  bool isJPunctuation(const char32_t character)
  {
    RECORD_CALL();
    return 0x3000 <= character && 0x303f >= character;
  }

  bool isLatinPunctuation(const char32_t character)
  {
    RECORD_CALL();
    if (0x2000 <= character && 0x206F >= character)
      return true;

    if (0x0020 <= character && 0x002f >= character)
      return true;

    if (0x003a <= character && 0x0040 >= character)
      return true;

    if (0x005b <= character && 0x0060 >= character)
      return true;

    return 0x007b <= character && 0x007e >= character;
  }

  bool isCyrillic(const char32_t character)
  {
    RECORD_CALL();
    return 0x0400 <= character && 0x04FF >= character;
  }

  bool isLatin(const char32_t character)
  {
    RECORD_CALL();
    return (0x0041 <= character && 0x005A >= character) || (0x0061 <= character && 0x007A >= character);
  }

  bool isEndsWithA(const char32_t character)
  {
    RECORD_CALL();
    std::u32string temp;
    temp.push_back(character);
    auto result = toRomaji(temp);
    return result.back() == 'a';
  }

  bool isEndsWithI(const char32_t character)
  {
    RECORD_CALL();
    std::u32string temp;
    temp.push_back(character);
    auto result = toRomaji(temp);
    return result.back() == 'i';
  }

  bool isEndsWithU(const char32_t character)
  {
    RECORD_CALL();
    std::u32string temp;
    temp.push_back(character);
    auto result = toRomaji(temp);
    return result.back() == 'u';
  }

  bool isEndsWithE(const char32_t character)
  {
    RECORD_CALL();
    std::u32string temp;
    temp.push_back(character);
    auto result = toRomaji(temp);
    return result.back() == 'e';
  }

  bool isEndsWithO(const char32_t character)
  {
    RECORD_CALL();
    std::u32string temp;
    temp.push_back(character);
    auto result = toRomaji(temp);
    return result.back() == 'o';
  }
}