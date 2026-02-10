/**
 * @file adjective.hpp
 * @brief Japanese adjective inflector (i-adjectives and na-adjectives)
 */

#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  /**
   * @brief Inflector for Japanese adjectives (形容詞) like 高い, 美しい
   *
   * Handles both i-adjective and na-adjective conjugation.
   * All conjugation logic is inherited from BaseInflector;
   * this subclass selects the Lua AdjectiveInflector backend.
   */
  class AdjectiveInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<AdjectiveInflector>;

    KAIWA_API AdjectiveInflector() : BaseInflector(InflectorType::Adjective) {}

    KAIWA_API AdjectiveInflector(const AdjectiveInflector &) = delete;
    KAIWA_API AdjectiveInflector &operator=(const AdjectiveInflector &) = delete;
  };
} // namespace Grammar
