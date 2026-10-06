/**
 * @file tour_mock.cc
 * @brief The tour's mock set (spec 031). See the header.
 */

#include "tour_mock.hh"

#include "kana_proc.hh"
#include "lang_catalog.hh"
#include "logger/log.hpp"
#include "nihongo/kanji_strokes.hh"
#include "nihongo/unicode_convert.hh"

#include <cstdint>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <set>
#include <stdexcept>

#define INCBIN_PREFIX tour_
#include "../../kaiwa_core/cpp/incbin.h"

/// Compiled in, like the release notes: the tour must have its words on the
/// very first start, before any download (FR-015).
INCTXT(TourMock, "tour_mock.yml");

namespace Tour
{

const MockWord *MockSet::word(std::string_view id) const
{
    const auto it = words.find(std::string(id));
    return it == words.end() ? nullptr : &it->second;
}

const MockKanji *MockSet::kanjiOf(std::string_view character) const
{
    const auto it = kanji.find(std::string(character));
    return it == kanji.end() ? nullptr : &it->second;
}

namespace
{
/// A field that must be there and be text.
std::string text(const YAML::Node &node, const char *field)
{
    const YAML::Node value = node[field];
    if (!value || !value.IsScalar())
    {
        throw std::runtime_error(std::format("'{}' is missing", field));
    }
    return value.as<std::string>();
}

std::string optionalText(const YAML::Node &node, const char *field)
{
    const YAML::Node value = node[field];
    return value && value.IsScalar() ? value.as<std::string>() : std::string();
}

std::vector<std::string> textList(const YAML::Node &node, const char *field)
{
    std::vector<std::string> out;
    const YAML::Node value = node[field];
    if (value && value.IsSequence())
    {
        for (const auto &item : value)
        {
            out.push_back(item.as<std::string>());
        }
    }
    return out;
}

PerLanguage perLanguage(const YAML::Node &node)
{
    PerLanguage out;
    if (node && node.IsMap())
    {
        for (const auto &entry : node)
        {
            out[entry.first.as<std::string>()] = entry.second.as<std::string>();
        }
    }
    return out;
}

PerLanguageList perLanguageList(const YAML::Node &node)
{
    PerLanguageList out;
    if (node && node.IsMap())
    {
        for (const auto &entry : node)
        {
            std::vector<std::string> list;
            if (entry.second.IsSequence())
            {
                for (const auto &item : entry.second)
                {
                    list.push_back(item.as<std::string>());
                }
            }
            else
            {
                list.push_back(entry.second.as<std::string>());
            }
            out[entry.first.as<std::string>()] = std::move(list);
        }
    }
    return out;
}

std::vector<MockLine> lines(const YAML::Node &node)
{
    std::vector<MockLine> out;
    if (!node || !node.IsSequence())
    {
        return out;
    }
    for (const auto &item : node)
    {
        MockLine line;
        line.text = text(item, "text");
        if (const YAML::Node tokens = item["tokens"]; tokens && tokens.IsSequence())
        {
            for (const auto &token : tokens)
            {
                line.tokens.push_back({text(token, "surface"), text(token, "word")});
            }
        }
        out.push_back(std::move(line));
    }
    return out;
}

MockWord wordOf(const std::string &id, const YAML::Node &node)
{
    MockWord word;
    word.id = id;
    word.surface = text(node, "surface");
    word.dictionaryForm = text(node, "dictionary_form");
    word.reading = text(node, "reading");
    word.wordClass = optionalText(node, "class");
    word.pos = perLanguage(node["pos"]);
    word.inflection = optionalText(node, "inflection");
    if (const YAML::Node accent = node["accent"]; accent && accent.IsSequence())
    {
        for (const auto &value : accent)
        {
            word.accent.push_back(value.as<int32_t>());
        }
    }
    word.kanaOnly = node["kana_only"] && node["kana_only"].as<bool>();
    word.kanjiPage = node["kanji_page"] && node["kanji_page"].as<bool>();
    word.meanings = perLanguageList(node["meanings"]);
    if (const YAML::Node examples = node["examples"]; examples && examples.IsSequence())
    {
        for (const auto &example : examples)
        {
            word.examples.push_back({text(example, "japanese"), perLanguage(example["translation"])});
        }
    }
    return word;
}

MockKanji kanjiOf(const std::string &character, const YAML::Node &node)
{
    MockKanji kanji;
    kanji.character = character;
    kanji.strokeCount = node["stroke_count"] ? node["stroke_count"].as<int32_t>() : 0;
    kanji.kun = textList(node, "kun");
    kanji.on = textList(node, "on");
    kanji.meanings = perLanguage(node["meanings"]);
    if (const YAML::Node strokes = node["strokes"]; strokes && strokes.IsSequence())
    {
        for (const auto &stroke : strokes)
        {
            kanji.strokes.push_back({text(stroke, "d"), optionalText(stroke, "type")});
        }
    }
    return kanji;
}

/// Whether @p d is written in KanjiVG's alphabet only and draws something.
bool strokeParses(const std::string &d)
{
    for (const char c : d)
    {
        if (std::isalpha(static_cast<uint8_t>(c)) != 0 && std::string_view("MmCcSs").find(c) == std::string::npos)
        {
            return false;
        }
    }
    return Nihongo::flattenSvgPath(d).size() >= 2;
}

void checkLine(const MockSet &set, const MockLine &line, const std::string &where, std::vector<std::string> &faults)
{
    std::size_t at = 0;
    for (const MockToken &token : line.tokens)
    {
        if (set.word(token.word) == nullptr)
        {
            faults.push_back(std::format("{}: token '{}' names no word '{}'", where, token.surface, token.word));
        }
        const std::size_t found = line.text.find(token.surface, at);
        if (found == std::string::npos)
        {
            faults.push_back(
                std::format("{}: token '{}' is not in the text after the one before it", where, token.surface));
            continue;
        }
        at = found + token.surface.size();
    }
}

void checkLanguages(const std::string &where, const std::vector<std::string> &have,
                    const std::vector<std::string> &languages, std::vector<std::string> &faults)
{
    for (const std::string &language : languages)
    {
        if (std::find(have.begin(), have.end(), language) == have.end())
        {
            faults.push_back(std::format("{}: no '{}'", where, language));
        }
    }
}

template <typename Map> std::vector<std::string> keysOf(const Map &map)
{
    std::vector<std::string> keys;
    for (const auto &[key, value] : map)
    {
        if constexpr (requires { value.empty(); })
        {
            if (value.empty())
            {
                continue;
            }
        }
        keys.push_back(key);
    }
    return keys;
}
} // namespace

std::vector<std::string> kanjiCharacters(std::string_view text)
{
    std::vector<std::string> out;
    for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(text))
    {
        if (KanaProc::isJKanji(cp))
        {
            out.push_back(UnicodeConvert::detail::utf32ToUtf8(std::u32string(1, cp)));
        }
    }
    return out;
}

Loaded parseMockSet(std::string_view yaml)
{
    Loaded loaded;
    try
    {
        const YAML::Node root = YAML::Load(std::string(yaml));
        MockSet set;
        set.version = root["version"] ? root["version"].as<int32_t>() : 0;
        if (set.version != kMockVersion)
        {
            loaded.error = std::format("version {} is not {}", set.version, kMockVersion);
            return loaded;
        }
        set.page = lines(root["page"]);
        set.subtitles = lines(root["subtitles"]);
        if (const YAML::Node words = root["words"]; words && words.IsMap())
        {
            for (const auto &entry : words)
            {
                const std::string id = entry.first.as<std::string>();
                set.words.emplace(id, wordOf(id, entry.second));
            }
        }
        if (const YAML::Node kanji = root["kanji"]; kanji && kanji.IsMap())
        {
            for (const auto &entry : kanji)
            {
                const std::string character = entry.first.as<std::string>();
                set.kanji.emplace(character, kanjiOf(character, entry.second));
            }
        }
        if (const YAML::Node searches = root["searches"]; searches && searches.IsMap())
        {
            for (const auto &entry : searches)
            {
                set.searches[entry.first.as<std::string>()] = textList(searches, entry.first.as<std::string>().c_str());
            }
        }
        loaded.set = std::move(set);
    }
    catch (const std::exception &e)
    {
        loaded.error = e.what();
    }
    return loaded;
}

std::vector<std::string> validate(const MockSet &set, const std::vector<std::string> &languages)
{
    std::vector<std::string> faults;

    // Rule 2: every token and every search names a word.
    for (std::size_t i = 0; i < set.page.size(); ++i)
    {
        checkLine(set, set.page[i], std::format("page[{}]", i), faults);
    }
    for (std::size_t i = 0; i < set.subtitles.size(); ++i)
    {
        checkLine(set, set.subtitles[i], std::format("subtitles[{}]", i), faults);
    }
    for (const auto &[query, ids] : set.searches)
    {
        for (const std::string &id : ids)
        {
            if (set.word(id) == nullptr)
            {
                faults.push_back(std::format("searches['{}']: no word '{}'", query, id));
            }
        }
    }

    // Rule 3: a card's kanji page has every kanji, every stroke drawable.
    for (const auto &[id, word] : set.words)
    {
        if (!word.kanjiPage)
        {
            continue;
        }
        for (const std::string &character : kanjiCharacters(word.dictionaryForm))
        {
            if (set.kanjiOf(character) == nullptr)
            {
                faults.push_back(std::format("words.{}: kanji {} is not in kanji", id, character));
            }
        }
    }
    for (const auto &[character, kanji] : set.kanji)
    {
        if (static_cast<int32_t>(kanji.strokes.size()) != kanji.strokeCount)
        {
            faults.push_back(std::format("kanji {}: {} strokes drawn, stroke_count {}", character, kanji.strokes.size(),
                                         kanji.strokeCount));
        }
        for (std::size_t i = 0; i < kanji.strokes.size(); ++i)
        {
            if (!strokeParses(kanji.strokes[i].d))
            {
                faults.push_back(std::format("kanji {}: stroke {} does not parse", character, i + 1));
            }
        }
        checkLanguages(std::format("kanji {} meanings", character), keysOf(kanji.meanings), languages, faults);
    }

    // Rule 4: every meaning, part of speech and translation in every language.
    for (const auto &[id, word] : set.words)
    {
        checkLanguages(std::format("words.{} meanings", id), keysOf(word.meanings), languages, faults);
        checkLanguages(std::format("words.{} pos", id), keysOf(word.pos), languages, faults);
        for (std::size_t i = 0; i < word.examples.size(); ++i)
        {
            checkLanguages(std::format("words.{} examples[{}]", id, i), keysOf(word.examples[i].translation), languages,
                           faults);
        }
    }

    // Rule 5: FR-004's inventory.
    const auto any = [&set](auto &&test)
    { return std::any_of(set.words.begin(), set.words.end(), [&](const auto &entry) { return test(entry.second); }); };
    if (!any([](const MockWord &w) { return w.kanjiPage && kanjiCharacters(w.dictionaryForm).size() >= 2; }))
    {
        faults.emplace_back("inventory: no word of two or more kanji with its kanji page");
    }
    if (!any([](const MockWord &w) { return !w.inflection.empty() && w.surface != w.dictionaryForm; }))
    {
        faults.emplace_back("inventory: no inflected word");
    }
    if (!any([](const MockWord &w) { return !w.accent.empty(); }))
    {
        faults.emplace_back("inventory: no word with a pitch accent");
    }
    if (!any([](const MockWord &w) { return w.kanaOnly; }))
    {
        faults.emplace_back("inventory: no kana-only word");
    }
    for (const auto &[id, word] : set.words)
    {
        if (word.kanjiPage && word.examples.empty())
        {
            faults.push_back(std::format("inventory: card word {} has no example", id));
        }
    }
    if (set.subtitles.size() < 3)
    {
        faults.push_back(std::format("inventory: {} subtitles, at least 3 needed", set.subtitles.size()));
    }
    if (set.page.empty())
    {
        faults.emplace_back("inventory: no page");
    }
    return faults;
}

std::string_view embeddedMockText()
{
    return {tour_TourMockData, tour_TourMockSize > 0 ? tour_TourMockSize - 1 : 0};
}

std::vector<std::string> shippedLanguages()
{
    std::set<std::string> codes;
    for (std::size_t i = 0; i < KaiwaUI::Lang::kEmbeddedLanguageFileCount; ++i)
    {
        codes.insert(KaiwaUI::Lang::kEmbeddedLanguageFiles[i].code);
    }
    return {codes.begin(), codes.end()};
}

const MockSet *mockSet()
{
    static const std::optional<MockSet> set = []() -> std::optional<MockSet>
    {
        Loaded loaded = parseMockSet(embeddedMockText());
        if (!loaded.set)
        {
            Log::get().log(TraceSeverity::error, "Tour: the mock set cannot be read: {}", loaded.error);
            return std::nullopt;
        }
        const auto faults = validate(*loaded.set, shippedLanguages());
        for (const std::string &fault : faults)
        {
            Log::get().log(TraceSeverity::error, "Tour: the mock set breaks its contract: {}", fault);
        }
        if (!faults.empty())
        {
            return std::nullopt;
        }
        LOG_INFO("Tour: mock set read, {} words, {} kanji\n", loaded.set->words.size(), loaded.set->kanji.size());
        return std::move(loaded.set);
    }();
    return set ? &*set : nullptr;
}

} // namespace Tour
