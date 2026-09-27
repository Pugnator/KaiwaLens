/*! \file jlpt_search.hpp*/
#pragma once

#include "dicts/corpus_base.hpp"
#include "dicts/query_cache.hpp"
#include <string_view>
/*! A JLPT search class */
namespace Search
{
class JlptSearch
{
  public:
    using Ptr = std::unique_ptr<JlptSearch>;
    explicit JlptSearch(Nihongo::CorpusBase *corpus) : base_(corpus)
    {
    }

    size_t stringDelimeter(std::u32string_view str) const;
    std::vector<uint32_t> get_words(uint32_t level) const;
    std::vector<uint32_t> get_voiced_words(uint32_t level) const;
    std::string get_word_by_id(uint32_t id) const;
    uint32_t get_id_by_word(const std::string &word) const;
    uint32_t level_by_word(const std::string &word) const;

  private:
    Nihongo::CorpusBase *base_;

    /// Prepared statements, reused across calls. mutable because the query
    /// methods are const: a cache is not part of the observable state.
    /// Preparing a statement dominated these queries - see PERF-ANALYSIS.md.
    mutable Nihongo::PreparedStatementCache stmtCache_;
};
} // namespace Search