/**
 * @file adverb.hpp
 * @brief Japanese adverb inflector
 */

#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  /**
   * @brief Inflector for Japanese adverbs (副詞)
   *
   * All conjugation logic is inherited from BaseInflector;
   * this subclass selects the Lua AdverbInflector backend.
   */
  class AdverbInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<AdverbInflector>;

    KAIWA_API AdverbInflector() : BaseInflector(InflectorType::Adverb) {}

    KAIWA_API AdverbInflector(const AdverbInflector &) = delete;
    KAIWA_API AdverbInflector &operator=(const AdverbInflector &) = delete;
  };
} // namespace Grammar
