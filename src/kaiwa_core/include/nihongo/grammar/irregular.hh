/**
 * @file irregular.hh
 * @brief Irregular verb inflector: する, くる and their compounds
 */

#pragma once

#include <memory>

#include "kaiwa_api.hh"
#include "nihongo/grammar/inflector_base.hh"

namespace Grammar
{
/**
 * @brief Inflector for する, くる and the compounds that end in them
 *        (勉強する, やってくる)
 *
 * All conjugation logic is inherited from BaseInflector; this subclass
 * selects the Lua IrregularInflector backend (inflection/irregular.lua).
 */
class IrregularInflector : public BaseInflector
{
  public:
    using Ptr = std::unique_ptr<IrregularInflector>;

    IrregularInflector() : BaseInflector(InflectorType::IrregVerb)
    {
    }

    IrregularInflector(const IrregularInflector &) = delete;
    IrregularInflector &operator=(const IrregularInflector &) = delete;
};
} // namespace Grammar
