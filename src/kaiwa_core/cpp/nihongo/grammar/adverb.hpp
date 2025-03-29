#pragma once
#include "kaiwa_api.hpp"
#include "inflector_base.hpp"
#include <memory>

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
