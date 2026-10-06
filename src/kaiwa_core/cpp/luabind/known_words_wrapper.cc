/// @file known_words_wrapper.cc
/// @brief KnownWords for scripts (spec 032 T059): the set SentenceSearch
/// asks whether a word is known.

#include <cstdint>
#include <lua.hpp>
#include <luabind/lua_bind.hh>

#include "known_words.hh"
#include "metrics/profiler.hh"

#include <string>

namespace LuaScripting
{
namespace
{
/// KnownWords.set() -> {word = true, ...}
int32_t KnownWords_set(lua_State *L)
{
    RECORD_CALL();
    const auto words = Notes::KnownWords::shared().words();
    lua_createtable(L, 0, static_cast<int32_t>(words.size()));
    for (const auto &word : words)
    {
        lua_pushboolean(L, 1);
        lua_setfield(L, -2, word.c_str());
    }
    return 1;
}

/// KnownWords.contains(word) -> bool
int32_t KnownWords_contains(lua_State *L)
{
    RECORD_CALL();
    lua_pushboolean(L, Notes::KnownWords::shared().contains(luaL_checkstring(L, 1)) ? 1 : 0);
    return 1;
}

/// KnownWords.refresh(): read Anki's items and the word list again.
int32_t KnownWords_refresh(lua_State *L)
{
    RECORD_CALL();
    (void)L;
    Notes::KnownWords::shared().refresh();
    return 0;
}

/// KnownWords.size() -> integer
int32_t KnownWords_size(lua_State *L)
{
    RECORD_CALL();
    lua_pushinteger(L, static_cast<lua_Integer>(Notes::KnownWords::shared().size()));
    return 1;
}
} // namespace

void registerKnownWords(lua_State *L)
{
    static const luaL_Reg functions[] = {{"set", KnownWords_set},
                                         {"contains", KnownWords_contains},
                                         {"refresh", KnownWords_refresh},
                                         {"size", KnownWords_size},
                                         {nullptr, nullptr}};
    luaL_newlib(L, functions);
    lua_setglobal(L, "KnownWords");
}
} // namespace LuaScripting
