/**
 * @file conjugation_tables.hh
 * @brief The word classes, conjugation rows and card labels of
 *        `inflection/conjugation_tables.lua`, read for C++.
 *
 * Every language rule lives in Lua (AGENTS.md). This bridge only carries the
 * answers across: which class a part of speech makes a word, which forms
 * the analyzer generates for that class and under which names, and what the
 * word card calls a form. It holds no list of its own.
 *
 * Same threading contract as the stemmer: call from the Lua/grammar chain;
 * each call takes the Lua lock for itself.
 */

#pragma once

#include <string>
#include <vector>

#include "kaiwa_api.hh"

namespace Grammar::ConjugationTables
{
/// What a part of speech makes of a word.
struct WordClass
{
    bool known = false;                  ///< some entry matched the part of speech
    bool conjugates = false;             ///< the word has forms
    std::string name;                    ///< the rows it conjugates by: "verb", "adjective", "i_adjective"
    std::vector<std::string> inflectors; ///< the backends that make the forms, tried in order
    std::vector<std::string> records;    ///< the stemmer records that may name a form: "ichidan", "godan", "irregular"
    std::string note;                    ///< for a word that does not conjugate
};

/// The class of a word whose part of speech is @p pos. `known` is false
/// when no entry matches (Unknown, Prenominal): no rows, no note.
KAIWA_API WordClass classOf(const std::string &pos);

/// The part of speech an entry conjugates by, from all its JMdict parts of
/// speech in order ("Godan verb"); empty when none conjugates (spec 032 T052).
KAIWA_API std::string entryPos(const std::vector<std::string> &posTexts);

/// One form of a class: the inflector method that makes it and the grammar
/// it carries. `dictionary`: the row is the dictionary form itself, which
/// needs no inflector.
struct Row
{
    std::string method;
    std::string label;
    std::string tense;
    std::string polarity;
    std::string formality;
    bool dictionary = false;
};

/// The rows of @p className for @p purpose: "detect" (what an inflected
/// word is compared against, first match wins) or "table" (the table the
/// grammar window shows). Empty for a class or purpose that has none.
KAIWA_API std::vector<Row> rows(const std::string &className, const std::string &purpose);

/// What the card calls a form. `family` is "combination" (the key names
/// the parts, card.inflection.*), "form" (the key is the form's name,
/// grammar.term.*) or empty (no bracket).
struct CardLabel
{
    std::string family;
    std::string key;
};

KAIWA_API CardLabel cardLabel(const std::string &tense, const std::string &polarity, const std::string &formality,
                              const std::string &formType);
} // namespace Grammar::ConjugationTables
