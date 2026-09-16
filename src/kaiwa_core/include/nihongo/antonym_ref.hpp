/**
 * @file antonym_ref.hpp
 * @brief One parsed antonym reference from JMdict's SenseElement.ant cell.
 *
 * Its own header, on purpose. Both nihongo/jmdict_search.hpp and
 * dict_search.hpp expose `antonyms_by_id` returning a vector of these, and a
 * vector's element type must be complete wherever the vector is used - a
 * forward declaration is not enough for callers that iterate it. Neither
 * search header can include the other without dragging in nihongo.hpp, which
 * has no include guard, so the type lives here where both can reach it.
 *
 * Spec 021, research R2: a cell holds `word` or `word・N` (1-based sense),
 * several joined by '\n'. Resolution to an entry is the caller's:
 * id_by_kanji first, then id_by_reading.
 */
#pragma once

#include <optional>
#include <string>

namespace Search
{
struct AntonymRef
{
    std::string word;
    /// Sense of the REFERENCED word, from `word・N`. May be absent.
    std::optional<int> sense;
    /// Sense of the SOURCE entry that recorded this antonym - which sense
    /// of 猫 is the opposite of タチ. Without it a round has to gloss its
    /// prompt from sense 1 and ask for the opposite of "cat". 0 when the
    /// corpus predates sense numbers.
    int sourceSense = 0;
};
} // namespace Search
