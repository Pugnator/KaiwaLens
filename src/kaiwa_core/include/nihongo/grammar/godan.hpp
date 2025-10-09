#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  class GodanInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<GodanInflector>;

    KAIWA_API GodanInflector() : BaseInflector(InflectorType::Godan) {}

    KAIWA_API GodanInflector(const GodanInflector &) = delete;
    KAIWA_API GodanInflector &operator=(const GodanInflector &) = delete;
  };
} // namespace Grammar
