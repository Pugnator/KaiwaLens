/**
 * @file furigana.cc
 * @brief Surface/reading alignment for ruby text (issue #289).
 */

#include "nihongo/furigana.hh"

#include "kana_proc.hh"
#include "luabind/lua_facade.hh"
#include "metrics/profiler.hh"
#include "nihongo/unicode_convert.hh"

#include <algorithm>

namespace Nihongo
{
namespace
{
/// Kana compare key: the surface may be katakana where the reading is
/// hiragana (カタカナ語 written with an okurigana tail, ダメな…), and those
/// must still anchor. Everything else compares as itself.
char32_t foldKana(char32_t cp)
{
    return KanaProc::isJKatakana(cp) ? KanaProc::katakanaToHiragana(cp) : cp;
}

bool isKanaCp(char32_t cp)
{
    // The prolonged sound mark and the iteration marks behave as kana for
    // alignment: they appear identically in surface and reading. Both kana
    // blocks already hold them (ー U+30FC, ゝゞ U+309D/E).
    return KanaProc::isJHiragana(cp) || KanaProc::isJKatakana(cp);
}

std::string toUtf8(const std::u32string &s)
{
    return s.empty() ? std::string() : UnicodeConvert::detail::utf32ToUtf8(s);
}

/// A maximal run of surface characters, all kana or all not.
struct Run
{
    std::u32string text;
    bool kana = false;
};

std::vector<Run> splitRuns(const std::u32string &surface)
{
    std::vector<Run> runs;
    for (char32_t cp : surface)
    {
        const bool kana = isKanaCp(cp);
        if (runs.empty() || runs.back().kana != kana)
        {
            runs.push_back(Run{std::u32string(1, cp), kana});
        }
        else
        {
            runs.back().text.push_back(cp);
        }
    }
    return runs;
}

/// Whole surface with the whole reading — the flat display, used whenever
/// alignment cannot be trusted.
std::vector<FuriganaSegment> wholeWord(const std::u32string &surface, const std::u32string &reading)
{
    std::vector<FuriganaSegment> out;
    if (surface.empty())
    {
        return out;
    }
    // A surface that already reads as its reading needs no ruby at all.
    std::u32string foldedSurface;
    foldedSurface.reserve(surface.size());
    for (char32_t cp : surface)
    {
        foldedSurface.push_back(foldKana(cp));
    }
    std::u32string foldedReading;
    foldedReading.reserve(reading.size());
    for (char32_t cp : reading)
    {
        foldedReading.push_back(foldKana(cp));
    }

    out.push_back(FuriganaSegment{toUtf8(surface), foldedSurface == foldedReading ? std::string() : toUtf8(reading)});
    return out;
}

/// Find `needle` in `haystack` at or after `from`, comparing folded kana.
std::size_t findFolded(const std::u32string &haystack, const std::u32string &needle, std::size_t from)
{
    if (needle.empty())
    {
        return from;
    }
    if (needle.size() > haystack.size())
    {
        return std::u32string::npos;
    }
    for (std::size_t start = from; start + needle.size() <= haystack.size(); ++start)
    {
        bool match = true;
        for (std::size_t i = 0; i < needle.size(); ++i)
        {
            if (foldKana(haystack[start + i]) != foldKana(needle[i]))
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            return start;
        }
    }
    return std::u32string::npos;
}
} // namespace

std::vector<FuriganaSegment> distributeFurigana(std::string_view surface, std::string_view reading)
{
    const std::u32string surface32 = UnicodeConvert::detail::utf8ToUtf32(surface);
    const std::u32string reading32 = UnicodeConvert::detail::utf8ToUtf32(reading);

    if (surface32.empty())
    {
        return {};
    }
    if (reading32.empty())
    {
        return {FuriganaSegment{std::string(surface), std::string()}};
    }

    const auto runs = splitRuns(surface32);

    // All kana: nothing to annotate, whatever the reading says.
    if (std::all_of(runs.begin(), runs.end(), [](const Run &r) { return r.kana; }))
    {
        return {FuriganaSegment{std::string(surface), std::string()}};
    }

    std::vector<FuriganaSegment> segments;
    std::size_t readPos = 0;

    for (std::size_t i = 0; i < runs.size(); ++i)
    {
        const Run &run = runs[i];

        if (run.kana)
        {
            // A kana run must appear in the reading, at readPos when it
            // follows another kana run and somewhere ahead when it closes a
            // kanji run.
            const std::size_t at = findFolded(reading32, run.text, readPos);
            if (at == std::u32string::npos)
            {
                return wholeWord(surface32, reading32);
            }
            if (at != readPos)
            {
                // Reading text was skipped without a kanji run to own it.
                return wholeWord(surface32, reading32);
            }
            segments.push_back(FuriganaSegment{toUtf8(run.text), std::string()});
            readPos = at + run.text.size();
            continue;
        }

        // Kanji run: its reading is everything up to the next kana anchor, or
        // the remainder when this run ends the word.
        std::size_t end = reading32.size();
        if (i + 1 < runs.size())
        {
            const std::u32string &anchor = runs[i + 1].text;
            const std::size_t at = findFolded(reading32, anchor, readPos);
            if (at == std::u32string::npos)
            {
                return wholeWord(surface32, reading32);
            }
            end = at;
        }

        if (end <= readPos)
        {
            // No reading left for a kanji run that must have one.
            return wholeWord(surface32, reading32);
        }

        segments.push_back(FuriganaSegment{toUtf8(run.text), toUtf8(reading32.substr(readPos, end - readPos))});
        readPos = end;
    }

    // Every mora must have been consumed; a leftover tail means the reading
    // does not describe this surface.
    if (readPos != reading32.size())
    {
        return wholeWord(surface32, reading32);
    }

    return segments;
}

std::vector<FuriganaSegment> distributeFuriganaInflected(std::string_view inflectedSurface,
                                                         std::string_view dictionarySurface,
                                                         std::string_view dictionaryReading)
{
    const std::u32string inflected32 = UnicodeConvert::detail::utf8ToUtf32(inflectedSurface);
    const std::u32string dictSurface32 = UnicodeConvert::detail::utf8ToUtf32(dictionarySurface);
    const std::u32string dictReading32 = UnicodeConvert::detail::utf8ToUtf32(dictionaryReading);

    if (inflected32.empty())
    {
        return {};
    }
    if (dictSurface32.empty() || dictReading32.empty())
    {
        return {FuriganaSegment{std::string(inflectedSurface), std::string()}};
    }
    if (inflected32 == dictSurface32)
    {
        return distributeFurigana(inflectedSurface, dictionaryReading);
    }

    // Shared stem, measured from the front: inflection changes the tail.
    std::size_t shared = 0;
    while (shared < inflected32.size() && shared < dictSurface32.size() &&
           foldKana(inflected32[shared]) == foldKana(dictSurface32[shared]))
    {
        ++shared;
    }

    // The stem has to cover every kanji, or the tail would swallow characters
    // that still need ruby (食べ|ました is fine; 食|べました is not).
    const std::size_t lastKanji = [&]
    {
        std::size_t last = 0;
        for (std::size_t i = 0; i < inflected32.size(); ++i)
        {
            if (!isKanaCp(inflected32[i]))
            {
                last = i + 1;
            }
        }
        return last;
    }();

    if (shared == 0 || shared < lastKanji)
    {
        return {FuriganaSegment{std::string(inflectedSurface), std::string()}};
    }

    // Align the shared stem against the matching prefix of the reading. The
    // dictionary tail (る in 食べる) contributes the same number of trailing
    // kana to the reading, so dropping it from both keeps them in step.
    const std::size_t dictTail = dictSurface32.size() - shared;
    if (dictTail > dictReading32.size())
    {
        return {FuriganaSegment{std::string(inflectedSurface), std::string()}};
    }
    const std::u32string stemSurface = inflected32.substr(0, shared);
    const std::u32string stemReading = dictReading32.substr(0, dictReading32.size() - dictTail);

    auto segments = distributeFurigana(toUtf8(stemSurface), toUtf8(stemReading));
    if (segments.empty())
    {
        return {FuriganaSegment{std::string(inflectedSurface), std::string()}};
    }

    // The inflected tail is kana the reader can already read.
    if (shared < inflected32.size())
    {
        segments.push_back(FuriganaSegment{toUtf8(inflected32.substr(shared)), std::string()});
    }
    return segments;
}

std::vector<FuriganaSegment> distributeFuriganaForDisplay(std::string_view scannedSurface,
                                                          std::string_view dictionarySurface,
                                                          std::string_view dictionaryReading)
{
    if (scannedSurface.empty() || scannedSurface == dictionarySurface)
    {
        return distributeFurigana(dictionarySurface, dictionaryReading);
    }
    return distributeFuriganaInflected(scannedSurface, dictionarySurface, dictionaryReading);
}

std::vector<FuriganaSegment> readingAnnotations(const std::string &surface, const std::string &dictionaryForm,
                                                const std::string &reading, const std::string &mode,
                                                const std::string &coverage)
{
    RECORD_CALL();
    auto segments = dictionaryForm.empty() ? distributeFurigana(surface, reading)
                                           : distributeFuriganaForDisplay(surface, dictionaryForm, reading);
    LuaScripting::LuaTableFacade policy("ReadingAnnotations");
    for (auto &segment : segments)
    {
        segment.furigana =
            policy.callFunction<std::string>("annotation", segment.text, segment.furigana, mode, coverage);
    }
    return segments;
}

std::string watchGrammarMask(const std::string &text)
{
    RECORD_CALL();
    LuaScripting::LuaTableFacade policy("ReadingAnnotations");
    return policy.callFunction<std::string>("grammarMask", text);
}

std::string watchInlineMeaning(const std::string &mask, std::size_t first, std::size_t last, const std::string &gloss)
{
    RECORD_CALL();
    LuaScripting::LuaTableFacade policy("ReadingAnnotations");
    return policy.callFunction<std::string>("inlineMeaning", mask, first, last, gloss);
}

} // namespace Nihongo
