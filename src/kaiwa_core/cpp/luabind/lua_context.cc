#include <cstdint>
#include <luabind/lua_context.hh>
#include "logger/log.hpp"

// The module's entry point is in this same library (kaiwa_module.cc).
extern "C" int32_t luaopen_kaiwa_core(lua_State *L);

namespace LuaScripting
{
lua_State *LuaContextManager::getLuaState() const
{
    return L_;
}

LuaContextManager &LuaContextManager::getInstance()
{
    static LuaContextManager instance;
    return instance;
}

LuaContextManager::LuaContextManager()
{
    LOG_DEBUG("Creating Lua context\n");
    L_ = luaL_newstate();
    if (!L_)
    {
        throw LuaException("Failed to create a new Lua state");
    }

    luaL_openlibs(L_);

    // require('kaiwa_core') is answered from this library itself, whatever
    // the file is called and wherever it was installed. It used to be
    // looked up as a file beside the executable, which the .deb does not
    // have (/usr/lib/kaiwalens/kaiwa_core.so, /usr/bin/kaiwalens): every Lua
    // rule failed to load there (field report, Ubuntu 26.04, 2026-09-29).
    lua_getglobal(L_, "package");
    lua_getfield(L_, -1, "preload");
    lua_pushcfunction(L_, luaopen_kaiwa_core);
    lua_setfield(L_, -2, "kaiwa_core");
    lua_pop(L_, 2);

    // Verify require is available
    lua_getglobal(L_, "require");
    if (!lua_isfunction(L_, -1))
    {
        LOG_DEBUG("Error: 'require' function not available after luaL_openlibs\n");
        lua_pop(L_, 1);
        throw LuaException("Error: 'require' function not available");
    }

    lua_pushstring(L_, "kaiwa_core");
    if (lua_pcall(L_, 1, 1, 0) != 0)
    {
        LOG_DEBUG("Error requiring 'kaiwa_core': {}\n", lua_tostring(L_, -1));
        lua_pop(L_, 1);
        throw LuaException("Error requiring 'kaiwa_core'");
    }

    LOG_DEBUG("Lua context created\n");
}

LuaContextManager::~LuaContextManager()
{
    lua_close(L_);
}
} // namespace LuaScripting