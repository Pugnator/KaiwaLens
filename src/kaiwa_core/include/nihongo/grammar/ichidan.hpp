#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  class IchidanInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<IchidanInflector>;

    KAIWA_API IchidanInflector() : BaseInflector(InflectorType::Ichidan) {}

    KAIWA_API IchidanInflector(const IchidanInflector &) = delete;
    KAIWA_API IchidanInflector &operator=(const IchidanInflector &) = delete;
  };
} // namespace Grammar
