#include "kaiwalens.hh"
#include "luabind/lua_bind.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <cstdint>

namespace LuaScripting
{
static int32_t Kaiwa_runScriptFromTextFile(lua_State *L)
{
    RECORD_CALL();
    const char *filename = luaL_checkstring(L, 1);
    bool result = runScriptFromTextFile(filename);
    lua_pushboolean(L, result);
    return 1;
}

void registerScriptUtilities(lua_State *L)
{
    LUA_REGISTER_FUNCTION(L, "runScriptFromTextFile", Kaiwa_runScriptFromTextFile)
}
} // namespace LuaScripting
