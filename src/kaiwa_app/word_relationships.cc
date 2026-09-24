/**
 * @file word_relationships.cc
 * @brief The card's relationships, from the search layer alone.
 */

#include "word_relationships.hpp"

#include <dict_search.hpp>

#include <algorithm>

namespace KaiwaUI
{

namespace
{
/// Enough to be useful on a card; きゅう alone has dozens of homophones.
constexpr std::size_t kPerList = 8;

/// Whether @p word belongs on @p list: a spelling, not the word itself,
/// not already there, and room left.
bool wanted(const std::vector<RelatedWord> &list, const std::string &word, const std::string &self)
{
    return list.size() < kPerList && !word.empty() && word != self &&
           std::none_of(list.begin(), list.end(), [&word](const RelatedWord &r) { return r.word == word; });
}

/// @p spelling as entry @p id describes it: its first gloss and its first
/// reading, each "" when the entry has none. The reading is left out when
/// it is the spelling itself - a kana word needs no reading shown.
RelatedWord describe(Search::DictSearch &search, uint32_t id, const std::string &spelling)
{
    RelatedWord related{spelling, {}, {}};
    if (const auto glosses = search.jmdict->gloss_by_id(id); !glosses.empty())
    {
        related.meaning = glosses.front();
    }
    if (const auto readings = search.jmdict->reading_by_id(id); !readings.empty() && readings.front() != spelling)
    {
        related.reading = readings.front();
    }
    return related;
}

/// The entry spelt @p word - by its kanji, else by its reading - as
/// describe() gives it. A word the dictionary does not know keeps no
/// meaning and no reading rather than guessed ones.
RelatedWord lookUp(Search::DictSearch &search, const std::string &word)
{
    auto ids = search.jmdict->id_by_kanji(word);
    if (ids.empty())
    {
        ids = search.jmdict->id_by_reading(word);
    }
    return ids.empty() ? RelatedWord{word, {}, {}} : describe(search, ids.front(), word);
}
} // namespace

WordRelationships gatherRelationships(Search::DictSearch &search, uint32_t entryId, const std::string &reading,
                                      const std::string &word)
{
    WordRelationships relations;
    if (search.jmdict)
    {
        if (!reading.empty())
        {
            for (const uint32_t id : search.jmdict->homophones_by_reading(reading))
            {
                if (id == entryId)
                {
                    continue;
                }
                // Homophones are kanji-form entries (021 research R1): the
                // spelling is what tells them apart.
                const auto spellings = search.jmdict->kanji_by_id(id);
                if (!spellings.empty() && wanted(relations.soundsLike, spellings.front(), word))
                {
                    relations.soundsLike.push_back(describe(search, id, spellings.front()));
                }
            }
        }
        if (entryId != 0)
        {
            for (const auto &ref : search.jmdict->antonyms_by_id(entryId))
            {
                if (wanted(relations.opposite, ref.word, word))
                {
                    relations.opposite.push_back(lookUp(search, ref.word));
                }
            }
        }
    }
    if (search.jmdict && search.synonyms && !word.empty())
    {
        for (const auto &synonym : search.synonyms->synonyms_by_word(word))
        {
            if (wanted(relations.family, synonym, word))
            {
                relations.family.push_back(lookUp(search, synonym));
            }
        }
    }
    return relations;
}

} // namespace KaiwaUI
