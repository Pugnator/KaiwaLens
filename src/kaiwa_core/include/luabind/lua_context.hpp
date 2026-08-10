#pragma once
#include <stdexcept>
#include <lua.hpp>

#include "luabind/lua_bind.hpp"
#include "luabind/module_config.hpp"

namespace LuaScripting
{
class LuaException : public std::runtime_error
{
  public:
    explicit LuaException(const std::string &message) : std::runtime_error("LuaException: " + message)
    {
    }
};

class LuaContextManager
{
  public:
    /// Owner of the process-wide lua_State.
    ///
    /// Threading: NOT SAFE, and not merely uncontended — this type holds no
    /// lock of any kind, and neither does anything between it and a Lua call
    /// (LuaTableFacade, BaseStemmer, WordAnalyzer). A lua_State carries its
    /// own value stack, GC state and interned-string table; two threads
    /// inside one corrupts all three.
    ///
    /// This contract is currently VIOLATED: the snippet worker reaches Lua
    /// through Grammar::Stemmer while the UI thread does the same from the
    /// grammar window. Tracked in #329. Until that is resolved, treat every
    /// Lua entry point as UI-thread-only.
    ///
    /// Lifetime: function-local static; the lua_State outlives every facade
    /// that borrows it.
    static LuaContextManager &getInstance();

    lua_State *getLuaState() const;

  private:
    LuaContextManager();
    ~LuaContextManager();

    lua_State *L_ = nullptr;
    LuaContextManager(const LuaContextManager &) = delete;
    LuaContextManager &operator=(const LuaContextManager &) = delete;
};
} // namespace LuaScripting
