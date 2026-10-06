/**
 * @file conjugation_tables.cc
 * @brief Bridge to the Lua ConjugationTables module (AGENTS.md: all
 *        language rules go through Lua).
 */

#include "nihongo/grammar/conjugation_tables.hh"

#include "luabind/lua_context.hh"
#include "luabind/lua_facade.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <cstdint>

namespace Grammar::ConjugationTables
{
namespace
{
constexpr const char *kModule = "ConjugationTables";

std::string readString(lua_State *L, int32_t tableIndex, const char *field)
{
    std::string result;
    lua_getfield(L, tableIndex, field);
    if (lua_type(L, -1) == LUA_TSTRING)
    {
        size_t len = 0;
        const char *value = lua_tolstring(L, -1, &len);
        result.assign(value, len);
    }
    lua_pop(L, 1);
    return result;
}

bool readBool(lua_State *L, int32_t tableIndex, const char *field)
{
    lua_getfield(L, tableIndex, field);
    const bool result = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return result;
}

/// The strings of the array @p field, in order.
std::vector<std::string> readStrings(lua_State *L, int32_t tableIndex, const char *field)
{
    std::vector<std::string> result;
    lua_getfield(L, tableIndex, field);
    if (lua_istable(L, -1))
    {
        const int32_t arrayIndex = lua_absindex(L, -1);
        const auto count = static_cast<lua_Integer>(lua_rawlen(L, arrayIndex));
        for (lua_Integer i = 1; i <= count; ++i)
        {
            lua_rawgeti(L, arrayIndex, i);
            if (lua_type(L, -1) == LUA_TSTRING)
            {
                size_t len = 0;
                const char *value = lua_tolstring(L, -1, &len);
                result.emplace_back(value, len);
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return result;
}

/// Calls @p function, then @p read with the returned table on top of the
/// stack, all under one lock (#329). A Lua error is logged and leaves the
/// result as @p read left it.
template <typename Read, typename... Args> void callAndRead(const char *function, Read &&read, Args &&...args)
{
    LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    LuaScripting::TableReference tableRef = LUA_NOREF;
    try
    {
        LuaScripting::LuaTableFacade facade(kModule);
        tableRef = facade.callFunction<LuaScripting::TableReference>(function, std::forward<Args>(args)...);
        lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
        if (lua_istable(L, -1))
        {
            read(L, lua_gettop(L));
        }
        lua_pop(L, 1);
    }
    catch (const LuaScripting::LuaException &e)
    {
        LOG_DEBUG("ConjugationTables.{}: {}\n", function, e.what());
    }
    if (tableRef > 0)
    {
        luaL_unref(L, LUA_REGISTRYINDEX, tableRef);
    }
}
} // namespace

WordClass classOf(const std::string &pos)
{
    RECORD_CALL();
    WordClass result;
    callAndRead(
        "classOf",
        [&result](lua_State *L, int32_t index)
        {
            result.known = !readString(L, index, "pos").empty();
            result.conjugates = readBool(L, index, "conjugates");
            result.name = readString(L, index, "class");
            result.inflectors = readStrings(L, index, "inflectors");
            result.records = readStrings(L, index, "records");
            result.note = readString(L, index, "note");
        },
        pos);
    return result;
}

std::string entryPos(const std::vector<std::string> &posTexts)
{
    RECORD_CALL();
    std::string result;
    LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    const int32_t top = lua_gettop(L);
    // The facade passes only scalars, and this takes a list.
    lua_getglobal(L, "require");
    lua_pushstring(L, kModule);
    if (lua_pcall(L, 1, 1, 0) == LUA_OK && lua_istable(L, -1))
    {
        lua_getfield(L, -1, "entryPos");
        lua_createtable(L, static_cast<int32_t>(posTexts.size()), 0);
        for (std::size_t i = 0; i < posTexts.size(); ++i)
        {
            lua_pushlstring(L, posTexts[i].data(), posTexts[i].size());
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
        if (lua_pcall(L, 1, 1, 0) == LUA_OK)
        {
            if (lua_type(L, -1) == LUA_TSTRING)
            {
                size_t len = 0;
                const char *value = lua_tolstring(L, -1, &len);
                result.assign(value, len);
            }
        }
        else
        {
            LOG_DEBUG("ConjugationTables.entryPos: {}\n", lua_isstring(L, -1) ? lua_tostring(L, -1) : "error");
        }
    }
    lua_settop(L, top);
    return result;
}

std::vector<Row> rows(const std::string &className, const std::string &purpose)
{
    RECORD_CALL();
    std::vector<Row> result;
    callAndRead(
        "rows",
        [&result](lua_State *L, int32_t index)
        {
            const auto count = static_cast<lua_Integer>(lua_rawlen(L, index));
            for (lua_Integer i = 1; i <= count; ++i)
            {
                lua_rawgeti(L, index, i);
                if (lua_istable(L, -1))
                {
                    const int32_t rowIndex = lua_absindex(L, -1);
                    Row row;
                    row.method = readString(L, rowIndex, "method");
                    row.label = readString(L, rowIndex, "label");
                    row.tense = readString(L, rowIndex, "tense");
                    row.polarity = readString(L, rowIndex, "polarity");
                    row.formality = readString(L, rowIndex, "formality");
                    row.dictionary = readBool(L, rowIndex, "dictionary");
                    result.push_back(std::move(row));
                }
                lua_pop(L, 1);
            }
        },
        className, purpose);
    return result;
}

CardLabel cardLabel(const std::string &tense, const std::string &polarity, const std::string &formality,
                    const std::string &formType)
{
    RECORD_CALL();
    CardLabel result;
    callAndRead(
        "cardLabel",
        [&result](lua_State *L, int32_t index)
        {
            result.family = readString(L, index, "family");
            result.key = readString(L, index, "key");
        },
        tense, polarity, formality, formType);
    return result;
}
} // namespace Grammar::ConjugationTables
