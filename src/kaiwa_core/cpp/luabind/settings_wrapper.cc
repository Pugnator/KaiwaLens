#include "kaiwalens.hh"
#include "settings/manager.hh"
#include "luabind/lua_bind.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <cstdint>

namespace LuaScripting
{
static int32_t Settings_getDictionaryNames(lua_State *L)
{
    RECORD_CALL();
    auto names = Settings::getDictionaryNames();
    return luaPushVectorString(L, names);
}

static int32_t Settings_getDictionaryUrls(lua_State *L)
{
    RECORD_CALL();
    const char *dictionaryName = luaL_checkstring(L, 1);
    auto urls = Settings::getDictionaryUrls(dictionaryName);
    return luaPushVectorString(L, urls);
}

static int32_t Settings_isDictionaryEnabled(lua_State *L)
{
    RECORD_CALL();
    const char *dictionaryName = luaL_checkstring(L, 1);
    bool result = Settings::isDictionaryEnabled(dictionaryName);
    lua_pushboolean(L, result);
    return 1;
}

static int32_t Settings_setDictionaryEnabled(lua_State *L)
{
    RECORD_CALL();
    const char *dictionaryName = luaL_checkstring(L, 1);
    bool enabled = lua_toboolean(L, 2) != 0;
    Settings::setDictionaryEnabled(dictionaryName, enabled);
    return 0;
}

static int32_t Settings_getDictionaryLastUpdate(lua_State *L)
{
    RECORD_CALL();
    const char *dictionaryName = luaL_checkstring(L, 1);
    time_t value = Settings::getDictionaryLastUpdate(dictionaryName);
    lua_pushinteger(L, value);
    return 1;
}

static int32_t Settings_setDictionaryLastUpdate(lua_State *L)
{
    RECORD_CALL();
    const char *dictionaryName = luaL_checkstring(L, 1);
    time_t value = luaL_checkinteger(L, 2);
    bool result = Settings::setDictionaryLastUpdate(dictionaryName, value);
    lua_pushboolean(L, result);
    return 1;
}

static int32_t Settings_getRomanizationMode(lua_State *L)
{
    RECORD_CALL();
    std::string mode = Settings::getRomanizationMode();
    lua_pushlstring(L, mode.c_str(), mode.size());
    return 1;
}

static int32_t Settings_getMainDatabasePath(lua_State *L)
{
    RECORD_CALL();
    std::string path = Settings::getMainDatabasePath();
    lua_pushlstring(L, path.c_str(), path.size());
    return 1;
}

void registerSettings(lua_State *L)
{
    static const luaL_Reg settingsLib[] = {{"getDictionaryNames", Settings_getDictionaryNames},
                                           {"getDictionaryUrls", Settings_getDictionaryUrls},
                                           {"isDictionaryEnabled", Settings_isDictionaryEnabled},
                                           {"setDictionaryEnabled", Settings_setDictionaryEnabled},
                                           {"getDictionaryLastUpdate", Settings_getDictionaryLastUpdate},
                                           {"setDictionaryLastUpdate", Settings_setDictionaryLastUpdate},
                                           {"getRomanizationMode", Settings_getRomanizationMode},
                                           {"getMainDatabasePath", Settings_getMainDatabasePath},
                                           {nullptr, nullptr}};

    luaL_newlib(L, settingsLib);
    lua_setglobal(L, "Settings");
    // Note: lua_setglobal already pops the table
}
} // namespace LuaScripting
