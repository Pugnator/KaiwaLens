#pragma once
#include "kaiwa_api.hpp"
#include "inflector_base.hpp"
#include <memory>

namespace Grammar
{
  class CopulaInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<CopulaInflector>;

    KAIWA_API CopulaInflector() : BaseInflector(InflectorType::Copula) {}

    KAIWA_API CopulaInflector(const GodanInflector &) = delete;
    KAIWA_API CopulaInflector &operator=(const CopulaInflector &) = delete;
  };
} // namespace Grammar
