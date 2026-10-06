/**
 * @file tour_mock.hh
 * @brief The tour's mock set (spec 031, contracts/tour-mock-format.md):
 *        every word, reading, meaning, kanji, example and subtitle the
 *        pretend screen shows. Pure: no window, no dictionary.
 *
 * The set is compiled in (tour_mock.yml) and read once. Nothing here asks
 * the learner's dictionaries anything: the tour must look the same before
 * they are downloaded (FR-002, FR-003). Whether the mock's facts agree with
 * the dictionaries is a test's question (TourMock.FactsMatchTheDictionaries),
 * never the tour's.
 */

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Tour
{

/// Per interface language: "en" -> text.
using PerLanguage = std::map<std::string, std::string>;
using PerLanguageList = std::map<std::string, std::vector<std::string>>;

struct MockToken
{
    std::string surface;
    /// A key of MockSet::words.
    std::string word;
};

/// A line of pretend text: the page's, a subtitle's.
struct MockLine
{
    std::string text;
    /// The words the popups and the reading line show, in order. Text
    /// between them (punctuation) belongs to no word.
    std::vector<MockToken> tokens;
};

struct MockExample
{
    std::string japanese;
    PerLanguage translation;
};

struct MockWord
{
    std::string id;
    std::string surface;
    std::string dictionaryForm;
    std::string reading;
    /// The JMdict class (n, prt, v5, v1, int, cop): a fact the facts test checks.
    std::string wordClass;
    /// The card's part-of-speech label, in our words.
    PerLanguage pos;
    /// A lang key the card already uses for an inflected form
    /// (card.inflection.polite_past); empty when the surface is the
    /// dictionary form.
    std::string inflection;
    /// UniDic accent types.
    std::vector<int32_t> accent;
    bool kanaOnly = false;
    /// The card's kanji page shows every kanji of the dictionary form.
    bool kanjiPage = false;
    PerLanguageList meanings;
    std::vector<MockExample> examples;
};

struct MockStroke
{
    /// KanjiVG's path alphabet (M/m, C/c, S/s) on its 109 x 109 box.
    std::string d;
    /// The stroke's shape glyph (㇐, ㇑ ...).
    std::string type;
};

struct MockKanji
{
    std::string character;
    int32_t strokeCount = 0;
    std::vector<std::string> kun;
    std::vector<std::string> on;
    PerLanguage meanings;
    std::vector<MockStroke> strokes;
};

struct MockSet
{
    int32_t version = 0;
    std::vector<MockLine> page;
    std::vector<MockLine> subtitles;
    std::map<std::string, MockWord> words;
    std::map<std::string, MockKanji> kanji;
    /// Query -> word ids. Anything else finds nothing.
    std::map<std::string, std::vector<std::string>> searches;

    const MockWord *word(std::string_view id) const;
    const MockKanji *kanjiOf(std::string_view character) const;
};

/// The one version this build reads (contract rule 1).
inline constexpr int32_t kMockVersion = 1;

/// The set as written, or why it could not be read: a YAML error, a missing
/// field, another version. Nothing is checked beyond reading; see validate.
struct Loaded
{
    std::optional<MockSet> set;
    std::string error;
};

Loaded parseMockSet(std::string_view yaml);

/// Every way @p set breaks the contract's rules 2-5, one line each; empty
/// when it keeps them. @p languages are the interface languages shipped,
/// each of which every meaning and translation must have.
std::vector<std::string> validate(const MockSet &set, const std::vector<std::string> &languages);

/// The embedded file's text.
std::string_view embeddedMockText();

/// The interface languages compiled in (the lang catalogue's codes).
std::vector<std::string> shippedLanguages();

/// The embedded set, read and validated once. Null when it could not be:
/// the reason is logged, and the tour says it cannot start.
const MockSet *mockSet();

/// Each kanji character of @p text, in order (UTF-8 out).
std::vector<std::string> kanjiCharacters(std::string_view text);

} // namespace Tour
