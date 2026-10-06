/// @file similar_kanji_wrapper.cc
/// @brief SimilarKanji.find(kanji, limit) for scripts and the CLI (spec 011
/// D001, spec 032 T045): the card's look-alikes, from the same shared pool.
///
/// Not a language rule: a similarity measure over the dictionary's own
/// decompositions, which is ranking by data (AGENTS.md).

#include <cstdint>
#include <lua.hpp>
#include <luabind/lua_bind.hh>

#include "metrics/profiler.hh"
#include "nihongo/kanji_similarity.hh"
#include "nihongo/unicode_convert.hh"
#include "settings/manager.hh"

#include <string>

namespace LuaScripting
{
namespace
{
void pushStrings(lua_State *L, const std::vector<std::string> &values)
{
    lua_createtable(L, static_cast<int32_t>(values.size()), 0);
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        lua_pushstring(L, values[i].c_str());
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
}

/// SimilarKanji.find(kanji, limit = 8) -> { {kanji, score, onlyHere, onlyThere}, ... }
int32_t SimilarKanji_find(lua_State *L)
{
    RECORD_CALL();
    const std::string kanji = luaL_checkstring(L, 1);
    const auto limit = static_cast<std::size_t>(luaL_optinteger(L, 2, 8));
    const std::u32string wide = UnicodeConvert::toUTF32(kanji);
    lua_newtable(L);
    if (wide.empty())
    {
        return 1;
    }
    Nihongo::LookAlikes &pool = Nihongo::LookAlikes::shared();
    if (!pool.loaded())
    {
        (void)pool.load(Settings::getMainDatabasePath());
    }
    const auto found = pool.find(static_cast<uint32_t>(wide.front()), limit);
    for (std::size_t i = 0; i < found.size(); ++i)
    {
        lua_createtable(L, 0, 4);
        lua_pushstring(L, found[i].literal.c_str());
        lua_setfield(L, -2, "kanji");
        lua_pushnumber(L, static_cast<lua_Number>(found[i].score));
        lua_setfield(L, -2, "score");
        pushStrings(L, found[i].onlyInTarget);
        lua_setfield(L, -2, "onlyHere");
        pushStrings(L, found[i].onlyInThis);
        lua_setfield(L, -2, "onlyThere");
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}
} // namespace

void registerSimilarKanji(lua_State *L)
{
    static const luaL_Reg functions[] = {{"find", SimilarKanji_find}, {nullptr, nullptr}};
    luaL_newlib(L, functions);
    lua_setglobal(L, "SimilarKanji");
}

} // namespace LuaScripting
