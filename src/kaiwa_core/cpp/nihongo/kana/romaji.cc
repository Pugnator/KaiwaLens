#include <algorithm>
#include <stdexcept>

#include "kana_proc.hh"
#include "nihongo/unicode_convert.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"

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
    case U'\u3042':
    case U'\u30A2':
        return U"'a";
    case U'\u3044':
    case U'\u30A4':
        return U"'i";
    case U'\u3046':
    case U'\u30A6':
        return U"'u";
    case U'\u3048':
    case U'\u30A8':
        return U"'e";
    case U'\u304A':
    case U'\u30AA':
        return U"'o";
    default:
        return std::u32string();
    }
}

void processUvularNRomaji(std::u32string &result, size_t &pos)
{
    result.replace(pos, 1, 1, U'n');

    if (pos + 1 >= result.size())
    {
        return;
    }

    if (const std::u32string replacement = disambiguateNVowel(result[pos + 1]); !replacement.empty())
    {
        result.replace(pos + 1, 1, replacement);
        pos++; // advance past 'n' so the caller's ++pos lands on the vowel, not the apostrophe
    }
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

    auto consonantPhonemesSubstitution =
        kana == KanaType::Katakana ? romajiKatakanaConsonantPhonemes : romajiHiraganaConsonantPhonemes;
    auto youonSubstitution = kana == KanaType::Katakana ? romajiKatakanaYouon : romajiHiraganaYouon;
    auto vowelsSubstitution = kana == KanaType::Katakana ? romajiKatakanaVowels : romajiHiraganaVowels;
    std::u32string result = input;
    normalizeRomaji(result);

    result = (kana == KanaType::Katakana) ? addChouonKatakana(result) : addChouonHiragana(result);
    // Keep the syllabic n separate from the following vowel/y syllable in
    // both scripts. The hiragana map has some n' entries, but katakana needs
    // the same behavior and an apostrophe must not survive in the output.
    for (std::size_t pos = 0; pos + 2 < result.size(); ++pos)
    {
        if (result[pos] == U'n' && result[pos + 1] == U'\'' &&
            std::u32string_view(U"aeiouy").find(result[pos + 2]) != std::u32string_view::npos)
        {
            result.replace(pos, 2, 1, kana == KanaType::Katakana ? U'ン' : U'ん');
        }
    }
    // Search for 3-character matches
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

    // Search for 2-character matches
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

    // Place chouon
    result = kana == KanaType::Katakana ? addChouonKatakana(result) : addChouonHiragana(result);
    // Place sokuon
    result = kana == KanaType::Katakana ? addSokuonToKatakana(result) : addSokuonToHiragana(result);
    // Check for irregular chouon like おおきい or えいが
    return replaceIrregularChouon(result);
}

static std::u32string transliterateRomajiRun(const std::u32string &input)
{
    std::u32string result = handleYouonRomaji(input);

    auto vowelsSubstitution = mergeMaps(romajiKatakanaVowels, romajiHiraganaVowels);
    auto consonantPhonemesSubstitution = mergeMaps(romajiKatakanaConsonantPhonemes, romajiHiraganaConsonantPhonemes);
    auto komojiSubstitution = mergeMaps(romajiKatakanaKomoji, romajiHiraganaKomoji);

    size_t pos = 0;
    while (pos < result.size())
    {
        // check for uvular n
        if (result[pos] == U'ん' || result[pos] == U'ン')
        {
            processUvularNRomaji(result, pos);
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
            continue;
        }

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

    return addChouonHepburn(addSokuonToRomajiKiriji(result));
}

std::u32string toRomaji(const std::u32string &input, RomanizationType type)
{
    RECORD_CALL();
    if (type != RomanizationType::Hepburn)
    {
        throw std::invalid_argument("Only Hepburn romanization is supported");
    }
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
        result += transliterateRomajiRun(input.substr(start, pos - start));
    }
    return result;
}

std::string fromRomaji(const std::string &input, KanaType kana)
{
    RECORD_CALL();
    std::string result = UnicodeConvert::toUTF8(fromRomaji(UnicodeConvert::toUTF32(input), kana));
    LOG_DEBUG("Transliterate from romaji to '{}':\n'{}'\n'{}'\n", kana == KanaType::Hiragana ? "hiragana" : "katakana",
              input, result);
    return result;
}

std::string toRomaji(const std::string &input, RomanizationType type)
{
    RECORD_CALL();
    std::string result = UnicodeConvert::toUTF8(toRomaji(UnicodeConvert::toUTF32(input), type));
    LOG_DEBUG("Transliterate to romaji:\n'{}'\n'{}'\n", input, result);
    return result;
}

std::u32string toRomaji(const char32_t *input, RomanizationType type)
{
    RECORD_CALL();
    const std::u32string str(input);
    return toRomaji(str, type);
}
} // namespace KanaProc
