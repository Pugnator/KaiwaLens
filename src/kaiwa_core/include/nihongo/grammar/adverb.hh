/**
 * @file adverb.hh
 * @brief Japanese adverb inflector
 */

#pragma once

#include <memory>

#include "kaiwa_api.hh"
#include "nihongo/grammar/inflector_base.hh"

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

    AdverbInflector() : BaseInflector(InflectorType::Adverb)
    {
    }

    AdverbInflector(const AdverbInflector &) = delete;
    AdverbInflector &operator=(const AdverbInflector &) = delete;
};
} // namespace Grammar
