#include <cstdint>
#include <luabind/lua_script_executor.hh>
#include "logger/log.hpp"
#include <luabind/lua_context.hh>
#include <luabind/lua_bind.hh>
#include "metrics/profiler.hh"

namespace LuaScripting
{
ScriptExecutor::ScriptExecutor()
{
    luactx = LuaContextManager::getInstance().getLuaState();
}

bool ScriptExecutor::loadScriptFromString(const char *script)
{
    RECORD_CALL();
    int32_t result = luaL_loadstring(luactx, script);
    if (result != LUA_OK)
    {
        const char *errorMessage = lua_tostring(luactx, -1);
        LOG_DEBUG("Lua Load Error: {}\n", errorMessage);
        return false;
    }
    return true;
}

bool ScriptExecutor::loadScriptFromTextFile(const char *fileName)
{
    RECORD_CALL();
    int32_t result = luaL_loadfile(luactx, fileName);
    if (result != LUA_OK)
    {
        const char *errorMessage = lua_tostring(luactx, -1);
        LOG_ERROR("Lua Load Error: {}\n", errorMessage != nullptr ? errorMessage : "(no message)");
        return false;
    }
    return true;
}

bool ScriptExecutor::loadScriptFromBinaryFile(const char * /*fileName*/)
{
    RECORD_CALL();
    return false;
}

void ScriptExecutor::loadScriptFromResource(const uint8_t *start, const uint8_t *end)
{
    RECORD_CALL();
    LuaLock luaLock(LuaContextManager::getInstance().stateMutex());
    lua_State *L = LuaContextManager::getInstance().getLuaState();

    const auto bytecodeSize = static_cast<std::size_t>(end - start);

    if (luaL_loadbuffer(L, reinterpret_cast<const char *>(start), bytecodeSize, "embedded_lua") == 0)
    {
        int32_t result = lua_pcall(L, 0, 0, 0);
        if (result != 0)
        {
            const char *errorMsg = lua_tostring(L, -1);
            LOG_DEBUG("Lua Error: {}\n", errorMsg);
        }
    }
    else
    {
        const char *errorMsg = lua_tostring(L, -1);
        LOG_DEBUG("Lua Load Error: {}\n", errorMsg);
    }

    lua_close(L);
}

bool ScriptExecutor::isFuncExists(const char *funcName)
{
    RECORD_CALL();
    lua_getglobal(luactx, funcName);
    if (lua_isfunction(luactx, lua_gettop(this->luactx)))
    {
        return true;
    }
    return false;
}

bool ScriptExecutor::execute()
{
    int32_t result = lua_pcall(luactx, 0, 0, 0);
    if (result != LUA_OK)
    {
        const char *errorMessage = lua_tostring(luactx, -1);
        LOG_ERROR("Lua Error: {}\n", errorMessage != nullptr ? errorMessage : "(no message)");
        return false;
    }
    return true;
}
} // namespace LuaScripting

bool runScriptFromTextFile(const char *fileName)
{
    // A script that does not load, or fails as it runs, has failed: a suite
    // that died before its runner reported was counted as passing, its
    // error said at debug level only (spec 038).
    auto scripter = std::make_unique<LuaScripting::ScriptExecutor>();
    return scripter->loadScriptFromTextFile(fileName) && scripter->execute();
}