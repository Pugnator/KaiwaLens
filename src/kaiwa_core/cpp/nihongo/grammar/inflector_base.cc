#include "nihongo/grammar/inflector_base.hpp"
#include "luabind/lua_facade.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include "nihongo/grammar/ichidan.hpp"
#include "nihongo/grammar/godan.hpp"
#include "nihongo/grammar/adjective.hpp"
#include "nihongo/grammar/adverb.hpp"
#include "nihongo/grammar/copula.hpp"

namespace Grammar
{
  class BaseInflector::Impl
  {
  public:
    explicit Impl(InflectorType type) : facade_(std::make_unique<LuaScripting::LuaTableFacade>(getFacadeNameForType(type)))
    {
    }

    LuaScripting::LuaTableFacade::Ptr facade_;
    std::string plainForm_ = std::string();
    std::string inflectedForm_ = std::string();

    void set(const std::string &plainForm)
    {
      this->plainForm_ = plainForm;
      this->inflectedForm_ = plainForm;
      int tableObj = facade_->callMethod<LuaScripting::TableReference>("new", plainForm);
      try
      {
        facade_->newSelfInstance(tableObj);
      }
      catch (const LuaScripting::LuaException &e)
      {
        LOG_DEBUG("BaseInflector Lua exception: {}", e.what());
        throw;
      }
    }

    std::string callMethod(const std::string &methodName)
    {
      RECORD_CALL();
      try
      {
        return facade_->callMethod<std::string>(methodName);
      }
      catch (const LuaScripting::LuaException &e)
      {
        LOG_DEBUG("Error calling a method {}: {}", methodName, e.what());
      }
      return std::string();
    }

  private:
    static std::string getFacadeNameForType(InflectorType type)
    {
      switch (type)
      {
      case InflectorType::Ichidan:
        return "IchidanInflector";
      case InflectorType::Godan:
        return "GodanInflector";
      case InflectorType::Adjective:
        return "AdjectiveInflector";
      case InflectorType::Adverb:
        return "AdverbInflector";
      case InflectorType::Copula:
        return "CopulaInflector";
      }
      throw std::runtime_error("Invalid inflector type");
    }
  };

  BaseInflector::BaseInflector(InflectorType type) : pimpl_(std::make_unique<Impl>(type))
  {
  }

  BaseInflector::~BaseInflector() = default;

  BaseInflector &BaseInflector::plainForm(const std::string &plainForm)
  {
    pimpl_->set(plainForm);
    return *this;
  }

  BaseInflector &BaseInflector::presentNegative()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("presentSimpleNegativeForm");
    return *this;
  }

  BaseInflector &BaseInflector::presentPlain()
  {
    // No-op: the plain present form is the dictionary form itself,
    // which is already set by plainForm(). This method exists for
    // API completeness in fluent conjugation chains.
    return *this;
  }

  BaseInflector &BaseInflector::pastPlain()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("pastSimpleForm");
    return *this;
  }

  BaseInflector &BaseInflector::pastNegative()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("pastSimpleNegativeForm");
    return *this;
  }

  BaseInflector &BaseInflector::presentNegativeContinous()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("presentContinuousNegativeForm");
    return *this;
  }

  BaseInflector &BaseInflector::presumptiveVolitional()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("volitionalSuggestiveForm");
    return *this;
  }

  BaseInflector &BaseInflector::pastPresumptive()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("pastPresumptiveForm");
    return *this;
  }

  BaseInflector &BaseInflector::passive()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("passiveForm");
    return *this;
  }

  BaseInflector &BaseInflector::potential()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("potentialForm");
    return *this;
  }

  BaseInflector &BaseInflector::causative()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("causativeForm");
    return *this;
  }

  BaseInflector &BaseInflector::conjunctive()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("conjunctiveForm");
    return *this;
  }

  BaseInflector &BaseInflector::causativePassive()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("causativePassiveForm");
    return *this;
  }

  BaseInflector &BaseInflector::imperative()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("imperativeForm");
    return *this;
  }

  BaseInflector &BaseInflector::politeForm()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("presentPoliteForm");
    return *this;
  }

  BaseInflector &BaseInflector::desire()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("desireForm");
    return *this;
  }

  BaseInflector &BaseInflector::easyToDo()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("easeOfActionForm");
    return *this;
  }

  BaseInflector &BaseInflector::difficultyToDo()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("difficultyOfActionForm");
    return *this;
  }

  BaseInflector &BaseInflector::excessiveness()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("excessiveActionForm");
    return *this;
  }

  BaseInflector &BaseInflector::simultaneous()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("simultaneousActionForm");
    return *this;
  }

  BaseInflector &BaseInflector::politeImparative()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("politeImperativeForm");
    return *this;
  }

  BaseInflector &BaseInflector::negative()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("negativeForm");
    return *this;
  }

  BaseInflector &BaseInflector::past()
  {
    pimpl_->inflectedForm_ = pimpl_->callMethod("pastForm");
    return *this;
  }

  BaseInflector &BaseInflector::restart()
  {
    pimpl_->inflectedForm_ = pimpl_->plainForm_;
    return *this;
  }

  std::string BaseInflector::String()
  {
    return pimpl_->inflectedForm_;
  }

  AnyInflector::AnyInflector(const std::string &plainForm)
      : plainForm_(plainForm)
  {
  }

  BaseInflector::Ptr AnyInflector::createInflector()
  {
    BaseInflector::Ptr inflector;
    try
    {
      inflector = std::make_unique<Grammar::IchidanInflector>();
      inflector->plainForm(plainForm_);
      return inflector;
    }
    catch (const LuaScripting::LuaException &e)
    {
      LOG_DEBUG("Not an ichidan verb");
    }

    try
    {
      inflector = std::make_unique<Grammar::GodanInflector>();
      inflector->plainForm(plainForm_);
      return inflector;
    }
    catch (const LuaScripting::LuaException &e)
    {
      LOG_DEBUG("Not a godan verb");
    }

    return nullptr;
  }
}
