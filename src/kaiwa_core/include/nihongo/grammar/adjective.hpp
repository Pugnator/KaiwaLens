#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  class AdjectiveInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<AdjectiveInflector>;

    KAIWA_API AdjectiveInflector() : BaseInflector(InflectorType::Adjective) {}

    KAIWA_API AdjectiveInflector(const AdjectiveInflector &) = delete;
    KAIWA_API AdjectiveInflector &operator=(const AdjectiveInflector &) = delete;
  };
} // namespace Grammar
