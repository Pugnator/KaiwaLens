/**
 * @file tokenizer_dicts.hpp
 * @brief ITokenizerDict adapter backed by the JMdict corpus dictionary.
 *
 * Wraps the exported Search::DictSearch facade so the Maximum Matching tokenizer
 * can run against real dictionary data. The pure algorithm in tokenizer.hpp stays
 * database-free; only this adapter touches the corpus.
 */

#pragma once

#include "kaiwa_api.hpp"
#include "nihongo/tokenizer.hpp"
#include "dict_search.hpp"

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
} // namespace Tokenizer
