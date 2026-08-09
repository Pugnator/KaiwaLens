/**
 * @file stemmer.hpp
 * @brief Convenience wrapper around BaseStemmer for Japanese word stemming
 */

#pragma once

#include "nihongo/grammar/stemmer_base.hpp"

namespace Grammar
{
/**
 * @brief Thin wrapper around BaseStemmer providing a simpler interface
 *
 * Usage:
 * @code
 * Grammar::Stemmer stemmer("食べた");
 * std::string plain = stemmer.getStemmed(); // "食べる"
 * @endcode
 */
class Stemmer : public BaseStemmer
{
  public:
    Stemmer() : BaseStemmer(std::string())
    {
    }
    explicit Stemmer(const std::string &word) : BaseStemmer(word)
    {
    }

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
} // namespace Grammar
