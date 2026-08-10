/**
 * @file inflector_base.hpp
 * @brief Base classes for Japanese word conjugation/inflection
 *
 * Provides the abstract BaseInflector class that drives all verb and adjective
 * conjugation through Lua scripting backends, and AnyInflector which
 * auto-detects verb class (ichidan vs godan) for a given dictionary form.
 */

#pragma once
#include <memory>
#include <string>

#include "kaiwa_api.hpp"

namespace Grammar
{
/**
 * @brief Identifies which Lua inflection backend to use
 *
 * @note IrregVerb is currently unused — irregular verbs are handled
 *       by the Ichidan/Godan backends with special-case logic.
 *       Kept for future expansion.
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
class BaseInflector
{
  protected:
    KAIWA_API explicit BaseInflector(InflectorType type);

  public:
    using Ptr = std::unique_ptr<BaseInflector>;

    // Deleted through Ptr-to-base by AnyInflector::createInflector and
    // WordAnalyzer::createInflectorForPos, so the destructor must be virtual
    // (#301). Survivable while every derived inflector is an empty type tag;
    // formally UB, and a real leak the moment one of them gains state.
    KAIWA_API virtual ~BaseInflector();

    KAIWA_API BaseInflector(const BaseInflector &) = delete;
    KAIWA_API BaseInflector &operator=(const BaseInflector &) = delete;

    /** @brief Set the dictionary (plain) form to conjugate from */
    KAIWA_API BaseInflector &plainForm(const std::string &plainForm);
    /** @brief Present negative: 食べる → 食べない */
    KAIWA_API BaseInflector &presentNegative();
    /** @brief Present plain (no-op — returns dictionary form) */
    KAIWA_API BaseInflector &presentPlain();
    /** @brief Past plain: 食べる → 食べた */
    KAIWA_API BaseInflector &pastPlain();
    /** @brief Past negative: 食べる → 食べなかった */
    KAIWA_API BaseInflector &pastNegative();
    /** @brief Present negative continuous (~ていない). Typo preserved for ABI compat. */
    KAIWA_API BaseInflector &presentNegativeContinous();
    /** @brief Presumptive/volitional: 食べる → 食べよう */
    KAIWA_API BaseInflector &presumptiveVolitional();
    /** @brief Past presumptive: 食べる → 食べたろう */
    KAIWA_API BaseInflector &pastPresumptive();
    /** @brief Passive: 食べる → 食べられる */
    KAIWA_API BaseInflector &passive();
    /** @brief Potential: 食べる → 食べられる */
    KAIWA_API BaseInflector &potential();
    /** @brief Causative: 食べる → 食べさせる */
    KAIWA_API BaseInflector &causative();
    /** @brief Causative-passive: 食べる → 食べさせられる */
    KAIWA_API BaseInflector &causativePassive();
    /** @brief Polite present: 食べる → 食べます */
    KAIWA_API BaseInflector &politeForm();
    /** @brief Desire (~たい): 食べる → 食べたい */
    KAIWA_API BaseInflector &desire();
    /** @brief Ease of action (~やすい): 食べる → 食べやすい */
    KAIWA_API BaseInflector &easyToDo();
    /** @brief Difficulty of action (~にくい): 食べる → 食べにくい */
    KAIWA_API BaseInflector &difficultyToDo();
    /** @brief Excessiveness (~すぎる): 食べる → 食べすぎる */
    KAIWA_API BaseInflector &excessiveness();
    /** @brief Simultaneous action (~ながら): 食べる → 食べながら */
    KAIWA_API BaseInflector &simultaneous();
    /** @brief Polite imperative (~てください). Typo preserved for ABI compat. */
    KAIWA_API BaseInflector &politeImparative();

    /** @brief Negative form */
    KAIWA_API BaseInflector &negative();
    /** @brief Past form */
    KAIWA_API BaseInflector &past();
    /** @brief Conjunctive / te-form: 食べる → 食べて */
    KAIWA_API BaseInflector &conjunctive();
    /** @brief Imperative: 食べる → 食べろ */
    KAIWA_API BaseInflector &imperative();

    /** @brief Reset inflected form back to dictionary form for a new chain */
    KAIWA_API BaseInflector &restart();

    /** @brief Return the current inflected form as a UTF-8 string */
    KAIWA_API std::string String();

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
