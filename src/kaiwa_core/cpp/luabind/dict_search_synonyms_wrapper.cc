#include <cstdint>
#include <lua.hpp>
#include "dict_search.hh"
#include <luabind/lua_bind.hh>
#include "logger/log.hpp"
#include "metrics/profiler.hh"

namespace LuaScripting
{
static std::shared_ptr<Search::DictSearch> &getDictSearchInstance()
{
    // Issue #269: one process-wide corpus connection for every binding.
    return Search::DictSearch::sharedInstance();
}

static int32_t DictSearch_synonyms_by_word(lua_State *L)
{
    std::string word = luaL_checkstring(L, -1);
    std::vector<std::string> synonyms = getDictSearchInstance()->synonyms->synonyms_by_word(word);
    return luaPushVectorString(L, synonyms);
}

static int32_t DictSearch_synonyms_all_words(lua_State *L)
{
    std::vector<std::string> words = getDictSearchInstance()->synonyms->all_words();
    return luaPushVectorString(L, words);
}

static const luaL_Reg DictSearchMethodsLib[] = {{"synonyms_by_word", DictSearch_synonyms_by_word},
                                                {"all_words", DictSearch_synonyms_all_words},
                                                {nullptr, nullptr}};

void registerSynonymsSearch(lua_State *L)
{
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "SynonymsSearch");
    // Note: lua_setglobal already pops the table
}
} // namespace LuaScripting