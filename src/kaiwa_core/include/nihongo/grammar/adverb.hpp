#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  class AdverbInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<AdverbInflector>;

    KAIWA_API AdverbInflector() : BaseInflector(InflectorType::Adverb) {}

    KAIWA_API AdverbInflector(const AdverbInflector &) = delete;
    KAIWA_API AdverbInflector &operator=(const AdverbInflector &) = delete;
  };
} // namespace Grammar
