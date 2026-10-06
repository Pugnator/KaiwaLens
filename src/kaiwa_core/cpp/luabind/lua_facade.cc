#include <cstdint>
#include <luabind/lua_facade.hh>

namespace LuaScripting
{
LuaTableFacade::LuaTableFacade(const std::string &luaModule) : L_(LuaContextManager::getInstance().getLuaState())
{
    if (!L_)
    {
        throw LuaException("Lua state is not initialised");
    }

    LOG_DEBUG("Loading module {}\n", luaModule);

    // require() runs module code on first load and touches the registry on
    // every call; both need the state to itself (#329).
    LuaLock luaLock(LuaContextManager::getInstance().stateMutex());

    const int32_t requireType = lua_getglobal(L_, "require");
    if (requireType != LUA_TFUNCTION)
    {
        lua_pop(L_, 1);
        throw LuaException("Error requiring module: global 'require' is not callable");
    }

    lua_pushstring(L_, luaModule.c_str());
    if (lua_pcall(L_, 1, 1, 0) != LUA_OK)
    {
        const char *error = lua_tostring(L_, -1);
        std::string message = error ? error : "unknown error";
        lua_pop(L_, 1);
        throw LuaException("Error requiring module '" + luaModule + "': " + message);
    }

    if (!lua_istable(L_, -1))
    {
        lua_pop(L_, 1);
        throw LuaException("Error loading module '" + luaModule + "': require did not return a table");
    }

    tableRef_ = luaL_ref(L_, LUA_REGISTRYINDEX);
    LOG_DEBUG("Module {} loaded successfully\n", luaModule);
}

LuaTableFacade::~LuaTableFacade()
{
    if (tableRef_ != LUA_NOREF)
    {
        LuaLock luaLock(LuaContextManager::getInstance().stateMutex());
        luaL_unref(L_, LUA_REGISTRYINDEX, tableRef_);
    }
}

void LuaTableFacade::newSelfInstance(int32_t self)
{
    LuaLock luaLock(LuaContextManager::getInstance().stateMutex());
    if (!checkLuaTable(L_, self))
    {
        std::string err = "Failed to create new instance: not a table.";
        LOG_DEBUG("[LUA]: {}\n", err);
        throw LuaException(err);
    }
    luaL_unref(L_, LUA_REGISTRYINDEX, tableRef_);
    tableRef_ = self;
}

bool LuaTableFacade::checkLuaTable(lua_State *L, int32_t tableRef)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    bool isTable = lua_istable(L, -1);
    lua_pop(L, 1); // Remove the table (or non-table) from the stack!
    return isTable;
}
} // namespace LuaScripting