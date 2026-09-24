/**
 * @file word_relationships.hpp
 * @brief What a word is related to, for the card (spec 022, US3, FR-007).
 *
 * Read from the SEARCH layer - JMdict's homophones and recorded antonyms, the
 * synonym dictionary's family - and never through the Kotoba Battle engine
 * (research R9): the engine owns rounds, pools and a match log, none of which
 * a word card should need, and the OCR app must not depend on the game. The
 * signature enforces it: all this gets is a Search::DictSearch.
 */
#pragma once

#include "word_card_model.hpp"

#include <cstdint>
#include <string>

namespace Search
{
class DictSearch;
}

namespace KaiwaUI
{

/**
 * @brief Gather the word's relationships.
 *
 * @param search   The dictionaries; a missing one contributes nothing.
 * @param entryId  The JMdict entry the card shows.
 * @param reading  Its kana reading - what "sounds like" is keyed on.
 * @param word     Its dictionary form - what the family is keyed on, and
 *                 what is left out of every list.
 */
WordRelationships gatherRelationships(Search::DictSearch &search, uint32_t entryId, const std::string &reading,
                                      const std::string &word);

} // namespace KaiwaUI
