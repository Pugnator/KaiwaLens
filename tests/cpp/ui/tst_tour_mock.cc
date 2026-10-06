/**
 * @file tst_tour_mock.cc
 * @brief The tour's mock set (spec 031 T003): the embedded file reads and
 *        keeps contracts/tour-mock-format.md's rules, and a file that breaks
 *        one is caught with the rule it broke.
 *
 * The small samples are ASCII apart from one kanji, written as escapes
 * (constitution: non-ASCII literals in C++).
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "tour/tour_mock.hh"

#include <dict_search.hh>
#include <nihongo/pitch_accent.hh>
#include <nihongo/unicode_convert.hh>

#include <algorithm>
#include <memory>
#include <string>

using namespace Tour;

namespace
{
/// "日"
constexpr const char *kSun = "\xe6\x97\xa5";

/// A set that keeps every rule, in two languages, with one kanji.
std::string goodSample()
{
    return std::string(R"(version: 1
page:
  - text: "aa bb"
    tokens:
      - {surface: "aa", word: alpha}
      - {surface: "bb", word: beta}
subtitles:
  - {text: "aa", tokens: [{surface: "aa", word: alpha}]}
  - {text: "bb", tokens: [{surface: "bb", word: beta}]}
  - {text: "aa", tokens: [{surface: "aa", word: alpha}]}
words:
  alpha:
    surface: ")") +
           kSun + kSun + R"("
    dictionary_form: ")" +
           kSun + kSun + R"("
    reading: "ab"
    class: n
    pos: {en: "noun", ru: "noun-ru"}
    accent: [1]
    kanji_page: true
    meanings: {en: ["first"], ru: ["first-ru"]}
    examples:
      - {japanese: "aa", translation: {en: "one", ru: "one-ru"}}
  beta:
    surface: "bbing"
    dictionary_form: "bb"
    reading: "bb"
    class: v5
    inflection: card.inflection.past
    kana_only: true
    pos: {en: "verb", ru: "verb-ru"}
    meanings: {en: ["second"], ru: ["second-ru"]}
kanji:
  ")" + kSun +
           R"(":
    stroke_count: 2
    meanings: {en: "sun", ru: "sun-ru"}
    strokes:
      - {type: "a", d: "M30,20C30,42 30,68 30,92"}
      - {type: "b", d: "M32,55C48,55 62,55 77,55"}
searches:
  "ab": [alpha]
)";
}

const std::vector<std::string> kTwo{"en", "ru"};

bool mentions(const std::vector<std::string> &faults, const std::string &needle)
{
    return std::any_of(faults.begin(), faults.end(),
                       [&](const std::string &fault) { return fault.find(needle) != std::string::npos; });
}

MockSet parsed(const std::string &yaml)
{
    Loaded loaded = parseMockSet(yaml);
    EXPECT_TRUE(loaded.set.has_value()) << loaded.error;
    return loaded.set.value_or(MockSet{});
}
} // namespace

TEST(TourMock, TheEmbeddedSetLoads)
{
    const Loaded loaded = parseMockSet(embeddedMockText());
    ASSERT_TRUE(loaded.set.has_value()) << loaded.error;
    EXPECT_EQ(loaded.set->version, kMockVersion);
    const auto faults = validate(*loaded.set, shippedLanguages());
    for (const auto &fault : faults)
    {
        ADD_FAILURE() << fault;
    }
    EXPECT_NE(mockSet(), nullptr) << "the tour's own accessor refuses what the test accepts";

    const auto sample = validate(parsed(goodSample()), kTwo);
    EXPECT_TRUE(sample.empty()) << (sample.empty() ? std::string() : sample.front());
}

TEST(TourMock, AnUnknownVersionIsRefused)
{
    std::string yaml = goodSample();
    yaml.replace(yaml.find("version: 1"), 10, "version: 2");
    const Loaded loaded = parseMockSet(yaml);
    EXPECT_FALSE(loaded.set.has_value());
    EXPECT_NE(loaded.error.find("version 2"), std::string::npos) << loaded.error;

    EXPECT_FALSE(parseMockSet("words: [").set.has_value()) << "broken YAML is refused, not half-read";
    EXPECT_FALSE(parseMockSet("version: 1\npage:\n  - tokens: []\n").set.has_value()) << "a line without its text";
}

TEST(TourMock, EveryTokenNamesAWord)
{
    std::string yaml = goodSample();
    yaml.replace(yaml.find("word: beta}"), 11, "word: gamma}");
    EXPECT_TRUE(mentions(validate(parsed(yaml), kTwo), "names no word 'gamma'"));

    std::string search = goodSample();
    search.replace(search.find("[alpha]"), 7, "[delta]");
    EXPECT_TRUE(mentions(validate(parsed(search), kTwo), "no word 'delta'"));

    std::string order = goodSample();
    order.replace(order.find("text: \"aa bb\""), 13, "text: \"bb aa\"");
    EXPECT_TRUE(mentions(validate(parsed(order), kTwo), "not in the text after the one before it"));
}

TEST(TourMock, EveryStrokeParses)
{
    std::string yaml = goodSample();
    yaml.replace(yaml.find("M32,55C48,55 62,55 77,55"), 24, "M32,55L77,55");
    EXPECT_TRUE(mentions(validate(parsed(yaml), kTwo), "stroke 2 does not parse")) << "L is not KanjiVG's alphabet";

    std::string count = goodSample();
    count.replace(count.find("stroke_count: 2"), 15, "stroke_count: 3");
    EXPECT_TRUE(mentions(validate(parsed(count), kTwo), "2 strokes drawn, stroke_count 3"));

    std::string missing = goodSample();
    missing.replace(missing.find("kanji:\n  \""), 6, "kanjx:");
    EXPECT_TRUE(mentions(validate(parsed(missing), kTwo), "is not in kanji"));

    // The real file's strokes, every one.
    const MockSet *set = mockSet();
    ASSERT_NE(set, nullptr);
    for (const auto &[character, kanji] : set->kanji)
    {
        EXPECT_EQ(static_cast<int32_t>(kanji.strokes.size()), kanji.strokeCount) << character;
    }
}

TEST(TourMock, TheInventoryIsPresent)
{
    std::string noAccent = goodSample();
    noAccent.replace(noAccent.find("accent: [1]"), 11, "accent: []");
    EXPECT_TRUE(mentions(validate(parsed(noAccent), kTwo), "no word with a pitch accent"));

    std::string noKana = goodSample();
    noKana.replace(noKana.find("kana_only: true"), 15, "kana_only: false");
    EXPECT_TRUE(mentions(validate(parsed(noKana), kTwo), "no kana-only word"));

    std::string noInflection = goodSample();
    noInflection.replace(noInflection.find("inflection: card.inflection.past"), 32, "inflection: \"\"");
    EXPECT_TRUE(mentions(validate(parsed(noInflection), kTwo), "no inflected word"));

    std::string twoSubtitles = goodSample();
    const auto third = twoSubtitles.find("  - {text: \"aa\", tokens", twoSubtitles.find("subtitles:") + 40);
    twoSubtitles.erase(third, twoSubtitles.find('\n', third) - third + 1);
    EXPECT_TRUE(mentions(validate(parsed(twoSubtitles), kTwo), "2 subtitles, at least 3 needed"));

    std::string noExample = goodSample();
    noExample.replace(noExample.find("examples:"), 9, "examplez:");
    EXPECT_TRUE(mentions(validate(parsed(noExample), kTwo), "card word alpha has no example"));
}

TEST(TourMock, EveryLanguageHasItsMeanings)
{
    // A third language shipped and not written: every meaning says so.
    const auto faults = validate(parsed(goodSample()), {"en", "ru", "de"});
    EXPECT_TRUE(mentions(faults, "words.alpha meanings: no 'de'"));
    EXPECT_TRUE(mentions(faults, "words.beta pos: no 'de'"));
    EXPECT_TRUE(mentions(faults, "examples[0]: no 'de'"));
    EXPECT_TRUE(mentions(faults, "meanings: no 'de'"));

    std::string empty = goodSample();
    empty.replace(empty.find("ru: [\"second-ru\"]"), 17, "ru: []");
    EXPECT_TRUE(mentions(validate(parsed(empty), kTwo), "words.beta meanings: no 'ru'")) << "an empty list is none";

    // The shipped languages are the lang catalogue's: English and Russian today.
    const auto shipped = shippedLanguages();
    EXPECT_NE(std::find(shipped.begin(), shipped.end(), "en"), shipped.end());
    EXPECT_NE(std::find(shipped.begin(), shipped.end(), "ru"), shipped.end());
}

// ──────────────────────────────────────────────────────────────────────
// Contract rule 6: the mock's facts are the dictionaries'. Its meanings and
// drawings are ours; a reading, an accent, a class or a stroke count that
// disagrees with JMdict, UniDic or KANJIDIC is a fact the mock got wrong.
// Skipped, with a notice, where there is no corpus.
// ──────────────────────────────────────────────────────────────────────
namespace
{
/// Whether JMdict's part-of-speech names describe the mock's class.
bool classMatches(const std::string &wordClass, const std::vector<std::string> &pos)
{
    const auto any = [&pos](const char *needle)
    {
        return std::any_of(pos.begin(), pos.end(),
                           [needle](const std::string &p) { return p.find(needle) != std::string::npos; });
    };
    if (wordClass == "n")
    {
        return any("noun");
    }
    if (wordClass == "prt")
    {
        return any("particle");
    }
    if (wordClass == "v5")
    {
        return any("Godan verb");
    }
    if (wordClass == "v1")
    {
        return any("Ichidan verb");
    }
    if (wordClass == "int")
    {
        return any("interjection") || any("expression");
    }
    if (wordClass == "cop")
    {
        return any("copula") || any("auxiliary verb") || any("expression");
    }
    return false;
}

/// A KANJIDIC reading as the mock writes it: no okurigana dot, no affix dash.
std::string bareReading(std::string reading)
{
    reading.erase(std::remove(reading.begin(), reading.end(), '-'), reading.end());
    if (const auto dot = reading.find('.'); dot != std::string::npos)
    {
        reading.erase(dot);
    }
    return reading;
}

bool contains(const std::vector<std::string> &list, const std::string &item)
{
    return std::find(list.begin(), list.end(), item) != list.end();
}
} // namespace

TEST(TourMock, FactsMatchTheDictionaries)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Kanji, KaiwaTest::Dict::UniDic);
    const MockSet *set = mockSet();
    ASSERT_NE(set, nullptr);
    auto search = std::make_unique<Search::DictSearch>();

    for (const auto &[id, word] : set->words)
    {
        SCOPED_TRACE("word " + id);
        // The entry: written as the dictionary form (or read so, for a kana
        // word), with the mock's reading among its readings.
        std::vector<uint32_t> ids = search->jmdict->id_by_kanji(word.dictionaryForm);
        const std::vector<uint32_t> byReading = search->jmdict->id_by_reading(word.dictionaryForm);
        ids.insert(ids.end(), byReading.begin(), byReading.end());
        bool readingFound = false;
        bool classFound = false;
        for (const uint32_t entry : ids)
        {
            if (!contains(search->jmdict->reading_by_id(entry), word.reading))
            {
                continue;
            }
            readingFound = true;
            classFound = classFound || classMatches(word.wordClass, search->jmdict->pos_by_id(entry));
        }
        EXPECT_TRUE(readingFound) << word.dictionaryForm << " read " << word.reading << " is not in JMdict";
        EXPECT_TRUE(classFound) << word.dictionaryForm << " is not a '" << word.wordClass << "' in JMdict";

        // Its accent: every value the mock draws is one UniDic gives.
        if (!word.accent.empty())
        {
            const std::vector<int32_t> accents =
                Nihongo::parseAccentTypes(search->unidict->accent_type_by_surface(word.dictionaryForm, word.reading));
            for (const int32_t accent : word.accent)
            {
                EXPECT_NE(std::find(accents.begin(), accents.end(), accent), accents.end())
                    << word.dictionaryForm << ": UniDic has no accent type " << accent;
            }
        }
    }

    for (const auto &[character, kanji] : set->kanji)
    {
        SCOPED_TRACE("kanji " + character);
        const auto cps = UnicodeConvert::detail::utf8ToUtf32(character);
        ASSERT_EQ(cps.size(), 1u);
        const uint32_t entry = search->kanjidict->id_by_code_point(static_cast<uint32_t>(cps.front()));
        ASSERT_NE(entry, 0u) << "not in KANJIDIC";
        EXPECT_EQ(static_cast<int32_t>(search->kanjidict->stroke_number_by_id(entry)), kanji.strokeCount);
        std::vector<std::string> kun;
        for (const auto &reading : search->kanjidict->kun_by_id(entry))
        {
            kun.push_back(bareReading(reading));
        }
        const std::vector<std::string> on = search->kanjidict->on_by_id(entry);
        for (const auto &reading : kanji.kun)
        {
            EXPECT_TRUE(contains(kun, reading)) << "KANJIDIC has no kun reading " << reading;
        }
        for (const auto &reading : kanji.on)
        {
            EXPECT_TRUE(contains(on, reading)) << "KANJIDIC has no on reading " << reading;
        }
    }
}
