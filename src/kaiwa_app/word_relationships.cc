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

/// The first gloss of @p id, "" when it has none.
std::string glossOf(Search::DictSearch &search, uint32_t id)
{
    const auto glosses = search.jmdict->gloss_by_id(id);
    return glosses.empty() ? std::string() : glosses.front();
}

/// The first gloss of the entry spelt @p word: by its kanji, else by its
/// reading. A word the dictionary does not know keeps no meaning rather
/// than a guessed one.
std::string meaningOf(Search::DictSearch &search, const std::string &word)
{
    if (!search.jmdict)
    {
        return {};
    }
    auto ids = search.jmdict->id_by_kanji(word);
    if (ids.empty())
    {
        ids = search.jmdict->id_by_reading(word);
    }
    return ids.empty() ? std::string() : glossOf(search, ids.front());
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
                    relations.soundsLike.push_back({spellings.front(), glossOf(search, id)});
                }
            }
        }
        if (entryId != 0)
        {
            for (const auto &ref : search.jmdict->antonyms_by_id(entryId))
            {
                if (wanted(relations.opposite, ref.word, word))
                {
                    relations.opposite.push_back({ref.word, meaningOf(search, ref.word)});
                }
            }
        }
    }
    if (search.synonyms && !word.empty())
    {
        for (const auto &synonym : search.synonyms->synonyms_by_word(word))
        {
            if (wanted(relations.family, synonym, word))
            {
                relations.family.push_back({synonym, meaningOf(search, synonym)});
            }
        }
    }
    return relations;
}

} // namespace KaiwaUI
