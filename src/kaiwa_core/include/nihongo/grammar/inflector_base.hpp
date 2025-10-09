#pragma once
#include <memory>
#include <string>

#include "kaiwa_api.hpp"

namespace Grammar
{
  enum class InflectorType
  {
    Ichidan,
    Godan,
    IrregVerb,
    Adjective,
    Adverb,
    Copula,
  };

  class BaseInflector
  {
  protected:
    KAIWA_API explicit BaseInflector(InflectorType type);

  public:
    using Ptr = std::unique_ptr<BaseInflector>;

    KAIWA_API ~BaseInflector();

    KAIWA_API BaseInflector(const BaseInflector &) = delete;
    KAIWA_API BaseInflector &operator=(const BaseInflector &) = delete;

    KAIWA_API BaseInflector &plainForm(const std::string &plainForm);
    KAIWA_API BaseInflector &presentNegative();
    KAIWA_API BaseInflector &presentPlain();
    KAIWA_API BaseInflector &pastPlain();
    KAIWA_API BaseInflector &pastNegative();
    KAIWA_API BaseInflector &presentNegativeContinous();
    KAIWA_API BaseInflector &presumptiveVolitional();
    KAIWA_API BaseInflector &pastPresumptive();
    KAIWA_API BaseInflector &passive();
    KAIWA_API BaseInflector &potential();
    KAIWA_API BaseInflector &causative();
    KAIWA_API BaseInflector &causativePassive();
    KAIWA_API BaseInflector &politeForm();
    KAIWA_API BaseInflector &desire();
    KAIWA_API BaseInflector &easyToDo();
    KAIWA_API BaseInflector &difficultyToDo();
    KAIWA_API BaseInflector &excessiveness();
    KAIWA_API BaseInflector &simultaneous();
    KAIWA_API BaseInflector &politeImparative();

    KAIWA_API BaseInflector &negative();
    KAIWA_API BaseInflector &past();
    KAIWA_API BaseInflector &conjunctive();
    KAIWA_API BaseInflector &imperative();

    KAIWA_API BaseInflector &restart();

    KAIWA_API std::string String();

  private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
  };

  class AnyInflector
  {
  public:
    KAIWA_API explicit AnyInflector(const std::string &plainForm);
    KAIWA_API BaseInflector::Ptr createInflector();

  private:
    std::string plainForm_;
  };

}
