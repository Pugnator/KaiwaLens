#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  class CopulaInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<CopulaInflector>;

    KAIWA_API CopulaInflector() : BaseInflector(InflectorType::Copula) {}

    KAIWA_API CopulaInflector(const CopulaInflector &) = delete;
    KAIWA_API CopulaInflector &operator=(const CopulaInflector &) = delete;
  };
} // namespace Grammar
