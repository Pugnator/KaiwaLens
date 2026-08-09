#include <list>
#include <algorithm>
#include <string>
#include <cstdint>

#include "kana_proc.hpp"
#include <logger/log.hpp>
#include "nihongo/unicode_convert.hpp"
namespace KanaProc
{
std::unordered_map<char32_t, char32_t> createCharacterMapHepburn()
{
    return {{U'a', U'ā'}, {U'i', U'ī'}, {U'u', U'ū'}, {U'e', U'ē'}, {U'o', U'ō'}};
}

char32_t getChouonHepburnReplacement(char32_t c, char32_t lastChar,
                                     const std::unordered_map<char32_t, char32_t> &characterMap)
{
    if (characterMap.contains(c) && lastChar == c)
    {
        return characterMap.at(c);
    }
    else if (lastChar == U'o' && c == U'u')
    {
        return U'ō';
    }
    else if (c == U'ー')
    {
        if (lastChar == U'a')
        {
            return U'ā';
        }
        else if (lastChar == U'i')
        {
            return U'ī';
        }
        else if (lastChar == U'u')
        {
            return U'ū';
        }
        else if (lastChar == U'e')
        {
            return U'ē';
        }
        else if (lastChar == U'o')
        {
            return U'ō';
        }
    }
    return c;
}

std::u32string addChouonHepburn(const std::u32string &input)
{
    std::u32string result;
    char32_t lastChar = 0;
    const auto characterMap = createCharacterMapHepburn();

    for (const auto &c : input)
    {
        char32_t replacement = getChouonHepburnReplacement(c, lastChar, characterMap);
        if (!result.empty() && replacement != c)
        {
            result.pop_back();
        }
        result += replacement;
        lastChar = c;
    }

    return result;
}

std::u32string addChouonPolivanov(const std::u32string &input)
{
    std::u32string result;
    char32_t lastChar = 0;

    for (const auto &c : input)
    {
        if (c == U'ー')
        {
            result += U':';
            continue;
        }
        if (lastChar == c)
        {
            if (c == U'а' || c == U'и' || c == U'у' || c == U'э' || c == U'о' || c == U'я' || c == U'ю' || c == U'ё')
            {
                result += U':';
            }
            else
            {
                result += c;
            }
        }
        else if (lastChar == U'а' || lastChar == U'и' || lastChar == U'у' || lastChar == U'э' || lastChar == U'о' ||
                 lastChar == U'я' || lastChar == U'ю' || lastChar == U'ё')
        {
            if (c == U'у')
            {
                result += U':';
            }
            else
            {
                result += c;
            }
        }
        else
        {
            result += c;
        }
        lastChar = c;
    }

    return result;
}

std::u32string addChouonHiragana(const std::u32string &input)
{
    std::u32string result;
    char32_t lastChar = 0;

    for (auto const &c : input)
    {
        if (c == U'ā')
        {
            result += U"a:";
        }
        else if (c == U'ī')
        {
            result += U"i:";
        }
        else if (c == U'ū')
        {
            result += U"u:";
        }
        else if (c == U'ē')
        {
            result += U"e:";
        }
        else if (c == U'ō')
        {
            result += U"o:";
        }
        else if (c == U':' && lastChar != 0) // Check if current char is ':' and not the first char
        {
            if (isEndsWithA(lastChar))
            {
                result += U'あ';
            }
            else if (isEndsWithI(lastChar))
            {
                result += U'い';
            }
            else if (isEndsWithU(lastChar))
            {
                result += U'う';
            }
            else if (isEndsWithE(lastChar))
            {
                result += U'い';
            }
            else if (isEndsWithE(lastChar))
            {
                result += U'え';
            }
            else if (isEndsWithO(lastChar))
            {
                result += U'う';
            }
            else
            {
                result += c; // Preserve the colon if none of the conditions match
            }
        }
        else
        {
            result += c;
        }

        lastChar = c;
    }

    return replaceIrregularChouon(result);
}

std::u32string addChouonKatakana(const std::u32string &input)
{
    std::u32string result;
    char32_t lastChar = 0;
    for (auto const &c : input)
    {
        if (c == U'ā')
        {
            result += U"aー";
        }
        else if (c == U'ī')
        {
            result += U"iー";
        }
        else if (c == U'ū')
        {
            result += U"uー";
        }
        else if (c == U'ē')
        {
            result += U"eー";
        }
        else if (c == U'ō')
        {
            result += U"oー";
        }
        else if (c == U':')
        {
            result += U"ー";
        }
        else if (c == U'ー' && lastChar != 0) // Check if current char is ':' and not the first char
        {
            result += c; // Preserve the colon if none of the conditions match
        }
        else
        {
            result += c;
        }

        lastChar = c;
    }

    return result;
}

} // namespace KanaProc