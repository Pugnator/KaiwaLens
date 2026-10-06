/**
 * @file sentence_search.cc
 * @brief Bridge to the Lua SentenceSearch module (AGENTS.md: all language
 *        rules go through Lua).
 */

#include "nihongo/sentence_search.hh"

#include "luabind/lua_context.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <cstdint>

namespace Nihongo::SentenceSearch
{
namespace
{
constexpr const char *kModule = "SentenceSearch";

void pushWords(lua_State *L, const std::vector<Word> &words)
{
    lua_createtable(L, static_cast<int32_t>(words.size()), 0);
    for (std::size_t i = 0; i < words.size(); ++i)
    {
        lua_createtable(L, 0, 3);
        lua_pushlstring(L, words[i].plainForm.data(), words[i].plainForm.size());
        lua_setfield(L, -2, "plain_form");
        lua_pushlstring(L, words[i].reading.data(), words[i].reading.size());
        lua_setfield(L, -2, "reading");
        lua_pushboolean(L, words[i].entry ? 1 : 0);
        lua_setfield(L, -2, "entry");
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
}

/// require(kModule)[function] on the stack, or false (stack as it was).
bool pushFunction(lua_State *L, const char *function)
{
    lua_getglobal(L, "require");
    lua_pushstring(L, kModule);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK || !lua_istable(L, -1))
    {
        LOG_DEBUG("SentenceSearch: {}\n", lua_isstring(L, -1) ? lua_tostring(L, -1) : "not a table");
        lua_pop(L, 1);
        return false;
    }
    lua_getfield(L, -1, function);
    lua_remove(L, -2);
    return lua_isfunction(L, -1) || (lua_pop(L, 1), false);
}
} // namespace

std::vector<bool> counted(const std::vector<Word> &words)
{
    RECORD_CALL();
    std::vector<bool> result(words.size(), false);
    LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    const int32_t top = lua_gettop(L);
    if (pushFunction(L, "countedList"))
    {
        pushWords(L, words);
        if (lua_pcall(L, 1, 1, 0) == LUA_OK && lua_istable(L, -1))
        {
            for (std::size_t i = 0; i < words.size(); ++i)
            {
                lua_rawgeti(L, -1, static_cast<lua_Integer>(i + 1));
                result[i] = lua_toboolean(L, -1) != 0;
                lua_pop(L, 1);
            }
        }
        else
        {
            LOG_DEBUG("SentenceSearch.countedList: {}\n", lua_isstring(L, -1) ? lua_tostring(L, -1) : "not a table");
        }
    }
    lua_settop(L, top);
    return result;
}

std::vector<std::size_t> rank(const std::vector<std::vector<Word>> &sentences, const std::vector<std::size_t> &lengths)
{
    RECORD_CALL();
    std::vector<std::size_t> order;
    LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    const int32_t top = lua_gettop(L);
    if (pushFunction(L, "rank"))
    {
        // rank(candidates, known = nil): nil asks KnownWords.
        lua_createtable(L, static_cast<int32_t>(sentences.size()), 0);
        for (std::size_t i = 0; i < sentences.size(); ++i)
        {
            lua_createtable(L, 0, 3);
            lua_pushinteger(L, static_cast<lua_Integer>(i + 1));
            lua_setfield(L, -2, "id");
            lua_pushinteger(L, static_cast<lua_Integer>(i < lengths.size() ? lengths[i] : 0));
            lua_setfield(L, -2, "length");
            pushWords(L, sentences[i]);
            lua_setfield(L, -2, "words");
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
        if (lua_pcall(L, 1, 1, 0) == LUA_OK && lua_istable(L, -1))
        {
            const auto count = static_cast<lua_Integer>(lua_rawlen(L, -1));
            for (lua_Integer i = 1; i <= count; ++i)
            {
                lua_rawgeti(L, -1, i);
                lua_getfield(L, -1, "id");
                const lua_Integer id = lua_tointeger(L, -1);
                lua_pop(L, 2);
                if (id >= 1 && static_cast<std::size_t>(id) <= sentences.size())
                {
                    order.push_back(static_cast<std::size_t>(id - 1));
                }
            }
        }
        else
        {
            LOG_DEBUG("SentenceSearch.rank: {}\n", lua_isstring(L, -1) ? lua_tostring(L, -1) : "not a table");
        }
    }
    lua_settop(L, top);
    if (order.size() != sentences.size())
    {
        // Whatever went wrong, every sentence is still offered, as fetched.
        order.clear();
        for (std::size_t i = 0; i < sentences.size(); ++i)
        {
            order.push_back(i);
        }
    }
    return order;
}
} // namespace Nihongo::SentenceSearch
