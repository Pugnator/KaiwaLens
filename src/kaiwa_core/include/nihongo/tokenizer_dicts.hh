/**
 * @file tokenizer_dicts.hh
 * @brief ITokenizerDict adapter backed by the JMdict corpus dictionary.
 *
 * Wraps the exported Search::DictSearch facade so the Maximum Matching tokenizer
 * can run against real dictionary data. The pure algorithm in tokenizer.hh stays
 * database-free; only this adapter touches the corpus.
 */

#pragma once

#include "kaiwa_api.hh"
#include "nihongo/tokenizer.hh"
#include "dict_search.hh"

#include <cstdint>
#include <optional>
#include <string_view>

namespace Tokenizer
{
/// Membership + id via JMdict kanji/reading columns.
class KAIWA_API JMDictTokenizerDict : public ITokenizerDict
{
  public:
    explicit JMDictTokenizerDict(Search::DictSearch::JMDICT *jmdict);

    bool contains(std::u32string_view word) const override;
    std::optional<std::uint32_t> lookupId(std::u32string_view word) const override;
    std::uint32_t frequency(std::u32string_view word) const override;

  private:
    Search::DictSearch::JMDICT *jm_;
};

/// Whether @p utf8 is a JMdict headword or reading (a keb or a reb), from the
/// process-wide surface index, built on first use. std::nullopt when the
/// index could not be built (an empty or unreadable dictionary): ask SQL.
/// What id_by_kanji and id_by_reading match is exactly this set, so false
/// means both would answer nothing.
KAIWA_API std::optional<bool> indexedSurface(Search::DictSearch::JMDICT *jmdict, std::string_view utf8);
} // namespace Tokenizer
