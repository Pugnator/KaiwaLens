/**
 * @file ichidan.hpp
 * @brief Ichidan (一段) verb inflector
 */

#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  /**
   * @brief Inflector for ichidan (一段 / ru-verbs) like 食べる, 見る
   *
   * All conjugation logic is inherited from BaseInflector;
   * this subclass simply selects the Lua IchidanInflector backend.
   */
  class IchidanInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<IchidanInflector>;

    KAIWA_API IchidanInflector() : BaseInflector(InflectorType::Ichidan) {}

    KAIWA_API IchidanInflector(const IchidanInflector &) = delete;
    KAIWA_API IchidanInflector &operator=(const IchidanInflector &) = delete;
  };
} // namespace Grammar
