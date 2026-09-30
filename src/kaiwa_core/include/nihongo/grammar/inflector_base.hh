/**
 * @file inflector_base.hh
 * @brief Base classes for Japanese word conjugation/inflection
 *
 * Provides the abstract BaseInflector class that drives all verb and adjective
 * conjugation through Lua scripting backends, and AnyInflector which
 * auto-detects verb class (ichidan vs godan) for a given dictionary form.
 */

#pragma once
#include <memory>
#include <string>

#include "kaiwa_api.hh"

namespace Grammar
{
/**
 * @brief Identifies which Lua inflection backend to use
 *
 * IrregVerb is the IrregularInflector backend (する, くる and their
 * compounds), which the analyzer's conjugation tables use for the
 * irregular class (inflection/conjugation_tables.lua).
 */
enum class InflectorType
{
    Ichidan,
    Godan,
    IrregVerb,
    Adjective,
    Adverb,
    Copula,
};

/**
 * @brief Abstract base for fluent-API Japanese word inflection
 *
 * Uses PIMPL to hide Lua scripting dependencies. Each conjugation method
 * returns `*this` for chaining, e.g.:
 * @code
 * inflector->plainForm("食べる").pastPlain().String(); // "食べた"
 * @endcode
 *
 * Call restart() between chains to reset to the dictionary form.
 *
 * @note Method names `presentNegativeContinous` and `politeImparative`
 *       contain known typos preserved for API compatibility.
 */
class KAIWA_API BaseInflector
{
  protected:
    explicit BaseInflector(InflectorType type);

  public:
    using Ptr = std::unique_ptr<BaseInflector>;

    // Deleted through Ptr-to-base by AnyInflector::createInflector and
    // WordAnalyzer::createInflectorForPos, so the destructor must be virtual
    // (#301). Survivable while every derived inflector is an empty type tag;
    // formally UB, and a real leak the moment one of them gains state.
    virtual ~BaseInflector();

    BaseInflector(const BaseInflector &) = delete;
    BaseInflector &operator=(const BaseInflector &) = delete;

    /** @brief Set the dictionary (plain) form to conjugate from */
    BaseInflector &plainForm(const std::string &plainForm);
    /** @brief Present negative: 食べる → 食べない */
    BaseInflector &presentNegative();
    /** @brief Present plain (no-op — returns dictionary form) */
    BaseInflector &presentPlain();
    /** @brief Past plain: 食べる → 食べた */
    BaseInflector &pastPlain();
    /** @brief Past negative: 食べる → 食べなかった */
    BaseInflector &pastNegative();
    /** @brief Present negative continuous (~ていない). Typo preserved for ABI compat. */
    BaseInflector &presentNegativeContinous();
    /** @brief Presumptive/volitional: 食べる → 食べよう */
    BaseInflector &presumptiveVolitional();
    /** @brief Past presumptive: 食べる → 食べたろう */
    BaseInflector &pastPresumptive();
    /** @brief Passive: 食べる → 食べられる */
    BaseInflector &passive();
    /** @brief Potential: 食べる → 食べられる */
    BaseInflector &potential();
    /** @brief Causative: 食べる → 食べさせる */
    BaseInflector &causative();
    /** @brief Causative-passive: 食べる → 食べさせられる */
    BaseInflector &causativePassive();
    /** @brief Polite present: 食べる → 食べます */
    BaseInflector &politeForm();
    /** @brief Desire (~たい): 食べる → 食べたい */
    BaseInflector &desire();
    /** @brief Ease of action (~やすい): 食べる → 食べやすい */
    BaseInflector &easyToDo();
    /** @brief Difficulty of action (~にくい): 食べる → 食べにくい */
    BaseInflector &difficultyToDo();
    /** @brief Excessiveness (~すぎる): 食べる → 食べすぎる */
    BaseInflector &excessiveness();
    /** @brief Simultaneous action (~ながら): 食べる → 食べながら */
    BaseInflector &simultaneous();
    /** @brief Polite imperative (~てください). Typo preserved for ABI compat. */
    BaseInflector &politeImparative();

    /** @brief Negative form */
    BaseInflector &negative();
    /** @brief Past form */
    BaseInflector &past();
    /** @brief Conjunctive / te-form: 食べる → 食べて */
    BaseInflector &conjunctive();
    /// The adverbial form (i-adjectives: the く form), `adverbialForm` in Lua.
    BaseInflector &adverbial();
    /** @brief Imperative: 食べる → 食べろ */
    BaseInflector &imperative();
    /// The form the Lua method @p luaMethod makes, for the rows of
    /// inflection/conjugation_tables.lua, which name their forms by method.
    BaseInflector &form(const std::string &luaMethod);

    /** @brief Reset inflected form back to dictionary form for a new chain */
    BaseInflector &restart(); //-V1071

    /** @brief Return the current inflected form as a UTF-8 string */
    std::string String();

  private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Auto-detecting inflector factory
 *
 * Attempts to create an IchidanInflector first, then falls back to
 * GodanInflector. Returns nullptr if the word doesn't match either class.
 */
class AnyInflector
{
  public:
    /** @brief Construct with a dictionary form to conjugate */
    KAIWA_API explicit AnyInflector(const std::string &plainForm);
    /** @brief Create the appropriate inflector, or nullptr on failure */
    KAIWA_API BaseInflector::Ptr createInflector();

  private:
    std::string plainForm_;
};

} // namespace Grammar
