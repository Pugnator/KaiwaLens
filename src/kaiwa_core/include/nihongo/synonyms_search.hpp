#pragma once

#include "dicts/corpus_base.hpp"

namespace Search
{
class SynonymsSearch
{
  public:
    using Ptr = std::unique_ptr<SynonymsSearch>;
    explicit SynonymsSearch(Nihongo::CorpusBase *corpus) : base_(corpus)
    {
    }

    std::vector<std::string> synonyms_by_word(const std::string &word) const;
    std::vector<std::string> all_words() const;

  private:
    Nihongo::CorpusBase *base_;
};
} // namespace Search