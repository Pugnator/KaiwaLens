/**
 * @file tour_views.cc
 * @brief The mock set as the real drawing's input (spec 031 T020). See the
 *        header.
 */

#include "tour_views.hh"

#include "nihongo/kanji_strokes.hh"
#include "nihongo/unicode_convert.hh"
#include "word_card_model.hh"

#include <map>

namespace Tour
{

std::string inLanguage(const PerLanguage &perLanguage, std::string_view language)
{
    if (const auto it = perLanguage.find(std::string(language)); it != perLanguage.end() && !it->second.empty())
    {
        return it->second;
    }
    if (const auto it = perLanguage.find("en"); it != perLanguage.end())
    {
        return it->second;
    }
    return perLanguage.empty() ? std::string() : perLanguage.begin()->second;
}

namespace
{
std::vector<std::string> listInLanguage(const PerLanguageList &perLanguage, std::string_view language)
{
    if (const auto it = perLanguage.find(std::string(language)); it != perLanguage.end() && !it->second.empty())
    {
        return it->second;
    }
    if (const auto it = perLanguage.find("en"); it != perLanguage.end())
    {
        return it->second;
    }
    return {};
}

/// The strokes of @p kanji, parsed once and kept: the card's row points at
/// them for as long as the program runs.
const std::vector<Nihongo::KanjiStroke> *strokesOf(const MockKanji &kanji)
{
    static std::map<std::string, std::vector<Nihongo::KanjiStroke>> parsed;
    auto it = parsed.find(kanji.character);
    if (it == parsed.end())
    {
        std::vector<std::string> paths;
        std::vector<std::string> types;
        for (const MockStroke &stroke : kanji.strokes)
        {
            paths.push_back(stroke.d);
            types.push_back(stroke.type);
        }
        it = parsed.emplace(kanji.character, Nihongo::buildKanjiStrokes(paths, types)).first;
    }
    return &it->second;
}

std::string joined(const std::vector<std::string> &items, const char *separator)
{
    std::string out;
    for (const std::string &item : items)
    {
        out += out.empty() ? item : separator + item;
    }
    return out;
}
} // namespace

std::vector<PopupInteraction::Word> popupWordsOf(const MockLine &line)
{
    std::vector<PopupInteraction::Word> words;
    std::size_t at = 0;
    for (const MockToken &token : line.tokens)
    {
        const std::size_t found = line.text.find(token.surface, at);
        if (found == std::string::npos)
        {
            continue;
        }
        if (found > at)
        {
            words.push_back({line.text.substr(at, found - at), false});
        }
        words.push_back({token.surface, true});
        at = found + token.surface.size();
    }
    if (at < line.text.size())
    {
        words.push_back({line.text.substr(at), false});
    }
    return words;
}

KaiwaUI::Popups::Model popupOf(const MockLine &line, KaiwaUI::PopupHost::Rect box)
{
    KaiwaUI::Popups::Model model;
    model.box = box;
    model.text = line.text;
    model.words = popupWordsOf(line);
    return model;
}

std::string wordIdAt(const MockLine &line, std::string_view surface)
{
    for (const MockToken &token : line.tokens)
    {
        if (token.surface == surface)
        {
            return token.word;
        }
    }
    return {};
}

KaiwaUI::Card::View cardViewOf(const MockSet &set, std::string_view wordId, std::string_view language,
                               const std::string &inflectionLabel)
{
    KaiwaUI::Card::View view;
    const MockWord *word = set.word(wordId);
    if (word == nullptr)
    {
        return view;
    }
    const std::vector<std::string> meanings = listInLanguage(word->meanings, language);
    view.snippet = word->surface;
    view.hasEntry = true;
    view.header = KaiwaUI::buildWordCardModel(word->surface, word->dictionaryForm, word->reading,
                                              meanings.empty() ? std::string() : meanings.front(), {},
                                              word->surface == word->dictionaryForm ? std::string() : inflectionLabel);
    view.accents = word->accent;

    KaiwaUI::Card::Entry entry;
    entry.id = 1;
    entry.surface = word->surface;
    if (!word->kanaOnly)
    {
        entry.kanji.push_back(word->dictionaryForm);
    }
    entry.readings.push_back(word->reading);
    entry.meanings = meanings;
    for (const MockExample &example : word->examples)
    {
        entry.examples.push_back({example.japanese, inLanguage(example.translation, language), {}});
    }
    view.entries.push_back(std::move(entry));

    if (word->kanjiPage)
    {
        for (const std::string &character : kanjiCharacters(word->dictionaryForm))
        {
            const MockKanji *kanji = set.kanjiOf(character);
            if (kanji == nullptr)
            {
                continue;
            }
            KaiwaUI::Card::KanjiRow row;
            const auto cps = UnicodeConvert::detail::utf8ToUtf32(character);
            row.cp = cps.empty() ? 0 : static_cast<uint32_t>(cps.front());
            row.kun = joined(kanji->kun, "  ");
            row.on = joined(kanji->on, "  ");
            row.meanings = inLanguage(kanji->meanings, language);
            row.strokeCount = static_cast<uint32_t>(kanji->strokeCount);
            row.strokes = strokesOf(*kanji);
            view.kanji.push_back(std::move(row));
        }
    }

    // The action row as a card with a voice shows it; Hear it makes no sound
    // here (FR-002), and Save asks no Anki.
    view.actions = KaiwaUI::cardActions({1, 0, true});
    view.voices = KaiwaUI::Card::Voices::Present;
    return view;
}

KaiwaUI::Strip::Line stripLineOf(const MockSet &set, const MockLine &subtitle)
{
    KaiwaUI::Strip::Line line;
    line.text = subtitle.text;
    for (const MockToken &token : subtitle.tokens)
    {
        KaiwaUI::Strip::Token stripToken;
        stripToken.surface = token.surface;
        if (const MockWord *word = set.word(token.word); word != nullptr)
        {
            stripToken.dictionaryForm = word->dictionaryForm;
            stripToken.reading = word->kanaOnly ? std::string() : word->reading;
            stripToken.entryId = 1;
        }
        line.tokens.push_back(std::move(stripToken));
    }
    line.noWordsRecognised = line.tokens.empty();
    return line;
}

} // namespace Tour
