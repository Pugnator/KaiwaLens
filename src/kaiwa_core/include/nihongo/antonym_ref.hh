/**
 * @file antonym_ref.hh
 * @brief One parsed antonym reference from JMdict's SenseElement.ant cell.
 *
 * Its own header, on purpose. Both nihongo/jmdict_search.hh and
 * dict_search.hh expose `antonyms_by_id` returning a vector of these, and a
 * vector's element type must be complete wherever the vector is used - a
 * forward declaration is not enough for callers that iterate it. Neither
 * search header can include the other without dragging in nihongo.hh, which
 * has no include guard, so the type lives here where both can reach it.
 *
 * Spec 021, research R2: a cell holds `word` or `word・N` (1-based sense),
 * several joined by '\n'. Resolution to an entry is the caller's:
 * id_by_kanji first, then id_by_reading.
 *
 * The parser for those cells is declared here too. SenseElement's `ant` and
 * `xref` columns share the format, so one parser serves both.
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Search
{
struct AntonymRef
{
    std::string word;
    /// Sense of the REFERENCED word, from `word・N`. May be absent.
    std::optional<int32_t> sense;
    /// Sense of the SOURCE entry that recorded this antonym - which sense
    /// of 猫 is the opposite of タチ. Without it a round has to gloss its
    /// prompt from sense 1 and ask for the opposite of "cat". 0 when the
    /// corpus predates sense numbers.
    int32_t sourceSense = 0;
};
} // namespace Search

namespace Nihongo::Antonym
{
/// One parsed dictionary reference: `インナー・1` → {"インナー", 1}.
struct Ref
{
    std::string word;
    std::optional<int32_t> sense;
};

/// Split a SenseElement.ant / .xref cell into references. Empty cell → empty.
std::vector<Ref> parseReferenceCell(const std::string &cell);
} // namespace Nihongo::Antonym
