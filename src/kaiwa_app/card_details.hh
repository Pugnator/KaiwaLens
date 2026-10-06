#pragma once
/**
 * @file card_details.hh
 * @brief What the word card shows beyond its entries, made off the screen.
 *
 * The analysis behind the header's brackets, the conjugation table, the
 * pitch accent, the two dictionaries' classes and the kanji with their
 * look-alikes: Lua and the corpus, all of it. The card used to ask for them
 * inside its first frame of each word; the snippet worker makes them now,
 * with the entries, and the card only reads them (owner, 2026-10-06: the UI
 * thread draws and does nothing else).
 *
 * Plain data, no renderer: the worker that fills it has none.
 */

#include "nihongo/grammar/constructions.hh"
#include "nihongo/grammar/parts_of_speech.hh"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class SnippetInfo;
namespace Search
{
class DictSearch;
}

struct CardDetails
{
    struct ConjugationRow
    {
        std::string label;
        std::string form;
        bool highlighted = false;
    };
    struct LookAlike
    {
        uint32_t codepoint = 0;
        std::string literal;
        std::string onlyInTarget;
        std::string onlyInThis;
    };
    /// KANJIDIC's facts for one character of the word (#338).
    struct Kanji
    {
        uint32_t cp = 0;
        std::string kun;
        std::string on;
        std::string meanings;
        uint32_t strokeCount = 0;
        std::vector<LookAlike> lookAlikes;
    };

    std::string dictionaryForm;
    std::string dictionaryReading;
    std::string gloss;
    std::vector<Grammar::ConstructionMatch> constructions;
    /// ConjugationTables::cardLabel's answer for the inflection, when the
    /// word is one; the card translates it.
    std::string inflectionFamily;
    std::string inflectionKey;
    std::vector<ConjugationRow> conjugation;
    uint32_t conjugationEntry = 0;
    std::vector<int32_t> accents;
    Grammar::PartsOfSpeech::Comparison partsOfSpeech;
    std::vector<Kanji> kanji;
};

/**
 * @brief The details of @p snippet's card, whose entries are @p info.
 *
 * On the snippet worker, with @p search's lock held: it queries @p search
 * and calls into Lua. Never on the UI thread.
 */
std::shared_ptr<const CardDetails> buildCardDetails(Search::DictSearch &search, const std::string &snippet,
                                                    const SnippetInfo &info);
