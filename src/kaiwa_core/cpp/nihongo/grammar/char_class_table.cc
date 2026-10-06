/**
 * @file char_class_table.cc
 * @brief Bridge to the Lua CharClasses module (spec 034).
 */

#include "nihongo/grammar/char_class_table.hh"

#include "luabind/lua_context.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <cstdint>
#include <map>
#include <mutex>

namespace Grammar
{
namespace
{
constexpr char32_t kBmp = 0x10000;

/// The classes and ranges of the module on top of the stack.
CharClasses readTable(lua_State *L, int32_t module)
{
    CharClasses table;
    std::map<std::string, std::uint8_t> index;
    lua_getfield(L, module, "classes");
    if (lua_istable(L, -1))
    {
        const auto count = static_cast<lua_Integer>(lua_rawlen(L, -1));
        for (lua_Integer i = 1; i <= count && i <= 32; ++i)
        {
            lua_rawgeti(L, -1, i);
            if (lua_istable(L, -1))
            {
                CharClasses::Class c;
                lua_getfield(L, -1, "name");
                c.name = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
                lua_pop(L, 1);
                lua_getfield(L, -1, "invoke");
                c.invoke = lua_toboolean(L, -1) != 0;
                lua_pop(L, 1);
                lua_getfield(L, -1, "group");
                c.group = lua_toboolean(L, -1) != 0;
                lua_pop(L, 1);
                lua_getfield(L, -1, "length");
                c.length = static_cast<int32_t>(lua_tointeger(L, -1));
                lua_pop(L, 1);
                lua_getfield(L, -1, "whole");
                c.whole = lua_toboolean(L, -1) != 0;
                lua_pop(L, 1);
                index[c.name] = static_cast<std::uint8_t>(table.classes.size());
                table.classes.push_back(std::move(c));
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    const auto defaultAt = index.find("DEFAULT");
    if (defaultAt == index.end())
    {
        return {};
    }
    table.defaultClass = defaultAt->second;
    table.classOfCp.assign(kBmp, table.defaultClass);
    table.kindsOf.assign(kBmp, 1u << table.defaultClass);

    lua_getfield(L, module, "ranges");
    if (lua_istable(L, -1))
    {
        const auto count = static_cast<lua_Integer>(lua_rawlen(L, -1));
        for (lua_Integer i = 1; i <= count; ++i)
        {
            lua_rawgeti(L, -1, i);
            if (lua_istable(L, -1))
            {
                lua_rawgeti(L, -1, 1);
                const auto first = static_cast<char32_t>(lua_tointeger(L, -1));
                lua_rawgeti(L, -2, 2);
                const auto last = static_cast<char32_t>(lua_tointeger(L, -1));
                lua_rawgeti(L, -3, 3);
                const std::string name = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
                lua_pop(L, 3);
                std::uint32_t kinds = 0;
                const auto own = index.find(name);
                if (own != index.end())
                {
                    kinds |= 1u << own->second;
                }
                lua_getfield(L, -1, "also");
                if (lua_istable(L, -1))
                {
                    const auto alsoCount = static_cast<lua_Integer>(lua_rawlen(L, -1));
                    for (lua_Integer k = 1; k <= alsoCount; ++k)
                    {
                        lua_rawgeti(L, -1, k);
                        if (const auto other = index.find(lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
                            other != index.end())
                        {
                            kinds |= 1u << other->second;
                        }
                        lua_pop(L, 1);
                    }
                }
                lua_pop(L, 1);
                if (own != index.end())
                {
                    for (char32_t c = first; c <= last && c < kBmp; ++c)
                    {
                        table.classOfCp[c] = own->second;
                        table.kindsOf[c] = kinds;
                    }
                }
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return table;
}

CharClasses load()
{
    LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    if (!L)
    {
        LOG_INFO("Character classes: no Lua state; unknown words go a character at a time\n");
        return {};
    }
    const int32_t top = lua_gettop(L);
    CharClasses table;
    lua_getglobal(L, "require");
    lua_pushstring(L, "CharClasses");
    if (lua_pcall(L, 1, 1, 0) == LUA_OK && lua_istable(L, -1))
    {
        table = readTable(L, lua_gettop(L));
    }
    else
    {
        LOG_INFO("Character classes: {}\n", lua_isstring(L, -1) ? lua_tostring(L, -1) : "not loaded");
    }
    lua_settop(L, top);
    if (table.empty())
    {
        LOG_INFO("Character classes: none read; unknown words go a character at a time\n");
    }
    else
    {
        LOG_INFO("Character classes: {} from CharClasses\n", table.classes.size());
    }
    return table;
}
} // namespace

const CharClasses &charClassTable()
{
    RECORD_CALL();
    static const CharClasses table = load();
    return table;
}
} // namespace Grammar
