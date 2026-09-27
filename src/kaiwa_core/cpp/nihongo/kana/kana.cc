#include "kana_proc.hpp"
#include "nihongo/unicode_convert.hpp"
#include "metrics/profiler.hpp"

namespace KanaProc
{
KAIWA_API std::string katakanaToHiragana(const std::string &katakana)
{
    std::u32string katakanaString = UnicodeConvert::toUTF32(katakana);
    std::u32string hiraganaString;

    for (char32_t katakanaChar : katakanaString)
    {
        // This should call the conversion function for Katakana to Hiragana
        hiraganaString.push_back(katakanaToHiragana(katakanaChar));
    }
    return UnicodeConvert::toUTF8(hiraganaString); // Convert back to UTF-8
}

KAIWA_API std::string hiraganaToKatakana(const std::string &hiragana)
{
    std::u32string hiraganaString = UnicodeConvert::toUTF32(hiragana);
    std::u32string katakanaString;

    for (char32_t hiraganaChar : hiraganaString)
    {
        // This should correctly add converted characters to katakanaString
        katakanaString.push_back(hiraganaToKatakana(hiraganaChar));
    }
    return UnicodeConvert::toUTF8(katakanaString); // Convert back to UTF-8
}

KAIWA_API char32_t katakanaToHiragana(char32_t katakana)
{
    if (katakana >= 0x30A1 && katakana <= 0x30F6)
    {
        return katakana - 0x60;
    }
    return katakana;
}

KAIWA_API char32_t hiraganaToKatakana(char32_t hiragana)
{
    if (hiragana >= 0x3041 && hiragana <= 0x3096)
    {
        return hiragana + 0x60;
    }
    return hiragana;
}
} // namespace KanaProc