#include <lua.hpp>
#include "dict_search.hpp"
#include <luabind/lua_bind.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
  static std::shared_ptr<Search::DictSearch>& getDictSearchInstance()
  {
    static auto inst = std::make_shared<Search::DictSearch>(); // NOSONAR — lazy init requires function-local static
    return inst;
  }

  static int DictSearch_synonyms_by_word(lua_State *L)
  {
    std::string word = luaL_checkstring(L, -1);
    std::vector<std::string> synonyms = getDictSearchInstance()->synonyms->synonyms_by_word(word);
    return luaPushVectorString(L, synonyms);
  }

  static int DictSearch_synonyms_all_words(lua_State *L)
  {
    std::vector<std::string> words = getDictSearchInstance()->synonyms->all_words();
    return luaPushVectorString(L, words);
  }

  static const luaL_Reg DictSearchMethodsLib[] = {
      {"synonyms_by_word", DictSearch_synonyms_by_word},
      {"all_words", DictSearch_synonyms_all_words},
      {nullptr, nullptr}};

  void registerSynonymsSearch(lua_State *L)
  {
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "SynonymsSearch");
    // Note: lua_setglobal already pops the table
  }
}