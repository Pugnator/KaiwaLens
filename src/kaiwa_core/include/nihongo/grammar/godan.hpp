/**
 * @file godan.hpp
 * @brief Godan (五段) verb inflector
 */

#pragma once

#include <memory>

#include "kaiwa_api.hpp"
#include "nihongo/grammar/inflector_base.hpp"

namespace Grammar
{
  /**
   * @brief Inflector for godan (五段 / u-verbs) like 書く, 読む, 話す
   *
   * All conjugation logic is inherited from BaseInflector;
   * this subclass simply selects the Lua GodanInflector backend.
   */
  class GodanInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<GodanInflector>;

    KAIWA_API GodanInflector() : BaseInflector(InflectorType::Godan) {}

    KAIWA_API GodanInflector(const GodanInflector &) = delete;
    KAIWA_API GodanInflector &operator=(const GodanInflector &) = delete;
  };
} // namespace Grammar
