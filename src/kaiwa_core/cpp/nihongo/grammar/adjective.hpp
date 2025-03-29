#pragma once
#include "kaiwa_api.hpp"
#include "inflector_base.hpp"
#include <memory>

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
