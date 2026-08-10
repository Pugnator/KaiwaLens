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

    IchidanInflector() : BaseInflector(InflectorType::Ichidan)
    {
    }

    IchidanInflector(const IchidanInflector &) = delete;
    IchidanInflector &operator=(const IchidanInflector &) = delete;
};
} // namespace Grammar
