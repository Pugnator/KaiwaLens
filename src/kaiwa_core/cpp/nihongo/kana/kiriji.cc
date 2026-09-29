#include "kana_proc.hh"
#include "nihongo/unicode_convert.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace
{
bool startsWithVowelSound(std::u32string_view romaji)
{
    if (romaji.empty())
    {
        return false;
    }

    const auto leadChar = static_cast<char>(romaji.front());
    const auto lead = static_cast<char>(std::tolower(static_cast<unsigned char>(leadChar)));
    switch (lead)
    {
    case 'a':
    case 'e':
    case 'i':
    case 'o':
    case 'u':
    case 'y':
        return true;
    default:
        return false;
    }
}

std::u32string nasalizedVowelReplacement(std::u32string_view romaji)
{
    if (romaji.empty())
    {
        return std::u32string();
    }

    const auto vowelChar = static_cast<char>(romaji.back());
    const auto vowel = static_cast<char>(std::tolower(static_cast<unsigned char>(vowelChar)));
    switch (vowel)
    {
    case 'a':
        return U"ъа";
    case 'i':
        return U"ъи";
    case 'u':
        return U"ъу";
    case 'e':
        return U"ъэ";
    case 'o':
        return U"ъо";
    default:
        return std::u32string();
    }
}

/**
 * @brief Handle uvular-N (ん) transliteration to Kiriji.
 * @return true if the caller should skip to the next position (continue).
 */
bool handleUvularNKiriji(std::u32string &result, size_t &pos)
{
    if (result[pos] != U'ん' && result[pos] != U'ン')
    {
        return false;
    }

    result.replace(pos, 1, U"н");

    if (pos + 1 >= result.size())
    {
        return false;
    }

    char32_t nextChar = result[pos + 1];
    const std::u32string nextRomaji = KanaProc::toRomaji(std::u32string(1, nextChar));

    if (!startsWithVowelSound(nextRomaji))
    {
        return true; // skip to next character
    }

    if (const std::u32string replacement = nasalizedVowelReplacement(nextRomaji); !replacement.empty())
    {
        result.replace(pos + 1, 1, replacement);
        ++pos;
    }
    return false; // fall through to rest of loop body
}

constexpr char32_t toLowerCyrillic(char32_t c) noexcept
{
    if (c >= U'А' && c <= U'Я')
    {
        return static_cast<char32_t>(c + (U'а' - U'А'));
    }
    if (c == U'Ё') //-V547
    {
        return U'ё';
    }
    return c;
}

void normalizeKirijiString(std::u32string &text)
{
    for (auto &ch : text)
    {
        ch = toLowerCyrillic(ch);
    }
}

} // namespace

namespace KanaProc
{
static std::u32string transliterateKirijiRun(const std::u32string &input)
{
    std::u32string result = handleYouonKiriji(input);

    auto vowelsSubstitution = mergeMaps(kirijiKatakanaVowels, kirijiHiraganaVowels);
    auto consonantPhonemesSubstitution = mergeMaps(kirijiKatakanaConsonantPhonemes, kirijiHiraganaConsonantPhonemes);
    auto komojiSubstitution = mergeMaps(kirijiKatakanaKomoji, kirijiHiraganaKomoji);

    size_t pos = 0;
    while (pos < result.size())
    {
        // check for uvular n
        if (handleUvularNKiriji(result, pos))
        {
            ++pos;
            continue;
        }

        if (isJPunctuation(result[pos]) || isLatinPunctuation(result[pos]))
        {
            ++pos;
            continue;
        }

        std::u32string match = result.substr(pos, 1);
        if (auto consonantPhonemesReplacement = consonantPhonemesSubstitution.find(match);
            consonantPhonemesReplacement != consonantPhonemesSubstitution.end())
        {
            result.replace(pos, 1, consonantPhonemesReplacement->second);
            pos += 2; // Skip current + next character
        }
        else
        {
            if (auto vowelsReplacement = vowelsSubstitution.find(match); vowelsReplacement != vowelsSubstitution.end())
            {
                result.replace(pos, 1, vowelsReplacement->second);
            }
            if (auto komojiReplacement = komojiSubstitution.find(match); komojiReplacement != komojiSubstitution.end())
            {
                result.replace(pos, 1, komojiReplacement->second);
            }
            ++pos;
        }
    }

    return addChouonPolivanov(addSokuonToRomajiKiriji(result));
}

std::u32string toKiriji(const std::u32string &input)
{
    RECORD_CALL();
    std::u32string result;
    result.reserve(input.size());
    std::size_t pos = 0;
    while (pos < input.size())
    {
        if (!isJHiragana(input[pos]) && !isJKatakana(input[pos]))
        {
            result += input[pos++];
            continue;
        }

        const std::size_t start = pos;
        do
        {
            ++pos;
        } while (pos < input.size() && (isJHiragana(input[pos]) || isJKatakana(input[pos])));
        result += transliterateKirijiRun(input.substr(start, pos - start));
    }
    return result;
}

std::u32string fromKiriji(const std::u32string &input, KanaType kana)
{
    RECORD_CALL();
    if (input.empty())
    {
        LOG_DEBUG("Input is empty");
        return std::u32string();
    }

    auto youonSubstitution = kana == KanaType::Katakana ? kirijiKatakanaYouon : kirijiHiraganaYouon;
    auto vowelsSubstitution = kana == KanaType::Katakana ? kirijiKatakanaVowels : kirijiHiraganaVowels;
    auto consonantPhonemesSubstitution =
        kana == KanaType::Katakana ? kirijiKatakanaConsonantPhonemes : kirijiHiraganaConsonantPhonemes;

    std::u32string result = input;
    normalizeKirijiString(result);

    for (std::size_t pos = 0; pos + 2 < result.size(); ++pos)
    {
        if (result[pos] == U'н' && result[pos + 1] == U'ъ' &&
            std::u32string_view(U"аиуэо").find(result[pos + 2]) != std::u32string_view::npos)
        {
            result.replace(pos, 2, 1, kana == KanaType::Katakana ? U'ン' : U'ん');
        }
    }

    {
        size_t pos = 0;
        while (pos < result.size())
        {
            for (const auto &[charPair, mappedKana] : youonSubstitution)
            {
                std::u32string match = result.substr(pos, mappedKana.size());
                if (mappedKana == match)
                {
                    result.replace(pos, match.size(), 1, charPair.first);
                    result.insert(pos + 1, 1, charPair.second);
                    break;
                }
            }
            ++pos;
        }
    }

    {
        size_t pos = 0;
        while (pos < result.size())
        {
            // Double check if we check against the 2-character match
            for (const auto &[replacement, mappedKana] : consonantPhonemesSubstitution)
            {
                std::u32string match = result.substr(pos, mappedKana.size());
                if (mappedKana == match)
                {
                    result.replace(pos, match.size(), replacement);
                    break;
                }
            }
            ++pos;
        }
    }

    {
        size_t pos = 0;
        while (pos < result.size())
        {
            // Double check if we check against the 1-character match
            for (const auto &[replacement, mappedKana] : vowelsSubstitution)
            {
                if (mappedKana == result.substr(pos, 1))
                {
                    result.replace(pos, 1, replacement);
                    break;
                }
            }
            ++pos;
        }
    }

    return kana == KanaType::Katakana ? addChouonKatakana(addSokuonToKatakana(result))
                                      : addChouonHiragana(addSokuonToHiragana(result));
}

std::string fromKiriji(const std::string &input, KanaType kana)
{
    RECORD_CALL();
    std::string result = UnicodeConvert::toUTF8(fromKiriji(UnicodeConvert::toUTF32(input), kana));
    LOG_DEBUG("Transliterate from kiriji to '{}':\n'{}'\n'{}'\n", kana == KanaType::Hiragana ? "hiragana" : "katakana",
              input, result);
    return result;
}

std::string toKiriji(const std::string &input)
{
    RECORD_CALL();
    std::string result = UnicodeConvert::toUTF8(toKiriji(UnicodeConvert::toUTF32(input)));
    LOG_DEBUG("Transliterate to kiriji:\n'{}'\n'{}'\n", input, result);
    return result;
}

KAIWA_API std::u32string toKiriji(const char32_t *input)
{
    RECORD_CALL();
    const std::u32string str(input);
    return toKiriji(str);
}
} // namespace KanaProc
