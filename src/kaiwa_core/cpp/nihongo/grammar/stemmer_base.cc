#include "stemmer_base.hpp"

#include <utility>

#include "lua_facade.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace Grammar
{
  namespace
  {
    constexpr const char *kDefaultStemmerModule = "MayBePosDeinflector";
  }

  class BaseStemmer::Impl
  {
  public:
    explicit Impl(std::string word)
        : facade_(std::make_unique<LuaScripting::LuaTableFacade>(kDefaultStemmerModule))
    {
      if (!word.empty())
      {
        setWord(std::move(word));
      }
    }

    void setWord(std::string word)
    {
      RECORD_CALL();

      input_ = std::move(word);
      bareStem_.clear();
      terminalForm_.clear();
      stems_.clear();
      possiblePos_.clear();

      if (input_.empty())
      {
        return;
      }

      int tableObj = facade_->callMethod<LuaScripting::TableReference>("new", input_);
      try
      {
        facade_->newSelfInstance(tableObj);
      }
      catch (const LuaScripting::LuaException &e)
      {
        LOG_DEBUG("BaseStemmer Lua exception: {}\n", e.what());
        throw e;
      }

      bareStem_ = callLua<std::string>("getBareStem");
      terminalForm_ = callLua<std::string>("getTerminalForm");
      stems_ = callLua<std::vector<std::string>>("getStems");
      possiblePos_ = callLua<std::vector<std::string>>("getPossiblePos");

      if (bareStem_.empty())
      {
        bareStem_ = input_;
      }
      if (terminalForm_.empty())
      {
        terminalForm_ = input_;
      }
      if (stems_.empty() && !bareStem_.empty())
      {
        stems_.push_back(bareStem_);
      }
    }

    const std::string &input() const
    {
      return input_;
    }

    const std::string &bareStem() const
    {
      return bareStem_;
    }

    const std::string &terminal() const
    {
      return terminalForm_;
    }

    const std::vector<std::string> &stems() const
    {
      return stems_;
    }

    const std::vector<std::string> &possiblePos() const
    {
      return possiblePos_;
    }

  private:
    template <typename T>
    T callLua(const std::string &method)
    {
      RECORD_CALL();
      try
      {
        return facade_->callMethod<T>(method);
      }
      catch (const LuaScripting::LuaException &e)
      {
        LOG_DEBUG("Error calling BaseStemmer method {}: {}\n", method, e.what());
      }
      return T();
    }

    LuaScripting::LuaTableFacade::Ptr facade_;
    std::string input_;
    std::string bareStem_;
    std::string terminalForm_;
    std::vector<std::string> stems_;
    std::vector<std::string> possiblePos_;
  };

  BaseStemmer::BaseStemmer(std::string word)
      : pimpl_(std::make_unique<Impl>(std::move(word)))
  {
  }

  BaseStemmer::~BaseStemmer() = default;

  BaseStemmer::BaseStemmer(BaseStemmer &&) noexcept = default;

  BaseStemmer &BaseStemmer::operator=(BaseStemmer &&) noexcept = default;

  BaseStemmer &BaseStemmer::word(const std::string &word)
  {
    pimpl_->setWord(word);
    return *this;
  }

  const std::string &BaseStemmer::word() const
  {
    return pimpl_->input();
  }

  std::string BaseStemmer::String() const
  {
    const auto &stemList = pimpl_->stems();
    if (!stemList.empty())
    {
      return stemList.front();
    }
    return pimpl_->bareStem();
  }

  std::string BaseStemmer::bareStem() const
  {
    return pimpl_->bareStem();
  }

  std::string BaseStemmer::terminalForm() const
  {
    return pimpl_->terminal();
  }

  std::vector<std::string> BaseStemmer::stems() const
  {
    return pimpl_->stems();
  }

  std::vector<std::string> BaseStemmer::possiblePos() const
  {
    return pimpl_->possiblePos();
  }
} // namespace Grammar