#pragma once
#include <memory>
#include <string>
#include <vector>

#include "kaiwa_api.hpp"

/*
 * Base class for Japanese word stemmers.
*/
  
namespace Grammar
{
  struct StemMatch
  {
    std::string base;
    std::vector<std::string> matches;
  };

  class BaseStemmer
  {
  public:
    using Ptr = std::unique_ptr<BaseStemmer>;

  protected:
    KAIWA_API explicit BaseStemmer(std::string word);
    KAIWA_API BaseStemmer(const BaseStemmer &) = delete;
    KAIWA_API BaseStemmer &operator=(const BaseStemmer &) = delete;

  public:
    KAIWA_API virtual ~BaseStemmer();

    KAIWA_API BaseStemmer(BaseStemmer &&) noexcept;
    KAIWA_API BaseStemmer &operator=(BaseStemmer &&) noexcept;

    KAIWA_API BaseStemmer &word(const std::string &word);
    KAIWA_API const std::string &word() const;

    KAIWA_API std::string String() const;
    KAIWA_API std::string bareStem() const;
    KAIWA_API std::string terminalForm() const;
    KAIWA_API std::vector<std::string> stems() const;
    KAIWA_API std::vector<std::string> possiblePos() const;
    KAIWA_API std::vector<std::string> ichidanPlainForms() const;
    KAIWA_API std::vector<std::string> godanPlainForms() const;
    KAIWA_API std::vector<std::string> irregularPlainForms() const;
    KAIWA_API std::vector<std::string> allPlainForms() const;
    KAIWA_API std::vector<StemMatch> ichidanDetails() const;
    KAIWA_API std::vector<StemMatch> godanDetails() const;
    KAIWA_API std::vector<StemMatch> irregularDetails() const;
    KAIWA_API std::string bestPlainForm() const;

  private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
  };
} // namespace Grammar