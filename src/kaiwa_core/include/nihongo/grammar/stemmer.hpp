#pragma once

#include "nihongo/grammar/stemmer_base.hpp"

namespace Grammar
{
  class Stemmer : public BaseStemmer
  {
  public:
    Stemmer() : BaseStemmer(std::string()) {}
    explicit Stemmer(const std::string &word) : BaseStemmer(word) {}

    Stemmer &setWord(const std::string &word)
    {
      BaseStemmer::word(word);
      return *this;
    }

    std::string getStemmed() const
    {
      return BaseStemmer::String();
    }
  };
}
