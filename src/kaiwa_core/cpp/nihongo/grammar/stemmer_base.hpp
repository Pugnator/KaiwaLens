#pragma once
#include <memory>
#include <string>
#include "kaiwa_api.hpp"

namespace Grammar
{
  class BaseStemmer
  {
  public:
    using Ptr = std::unique_ptr<BaseStemmer>;

  protected:
    KAIWA_API explicit BaseStemmer(std::string word);
    KAIWA_API BaseStemmer(const BaseStemmer &) = delete;
    KAIWA_API BaseStemmer &operator=(const BaseStemmer &) = delete;
  };
} // namespace Grammar