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
