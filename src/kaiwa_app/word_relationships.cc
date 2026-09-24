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

void addOnce(std::vector<std::string> &list, const std::string &word, const std::string &self)
{
    if (list.size() < kPerList && !word.empty() && word != self &&
        std::find(list.begin(), list.end(), word) == list.end())
    {
        list.push_back(word);
    }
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
                if (!spellings.empty())
                {
                    addOnce(relations.soundsLike, spellings.front(), word);
                }
            }
        }
        if (entryId != 0)
        {
            for (const auto &ref : search.jmdict->antonyms_by_id(entryId))
            {
                addOnce(relations.opposite, ref.word, word);
            }
        }
    }
    if (search.synonyms && !word.empty())
    {
        for (const auto &synonym : search.synonyms->synonyms_by_word(word))
        {
            addOnce(relations.family, synonym, word);
        }
    }
    return relations;
}

} // namespace KaiwaUI
