#include <lua.hpp>
#include "dict_search.hpp"
#include <luabind/lua_bind.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
  static std::shared_ptr<Search::DictSearch> instance;

  static void checkDictSearchInstance()
  {
    if (!instance)
    {
      instance = std::make_shared<Search::DictSearch>();
    }
  }

  static int DictSearch_vector_graphics_for_code_point(lua_State *L)
  {
    RECORD_CALL();
    checkDictSearchInstance();
    uint32_t id = luaL_checkinteger(L, -1);
    auto result = instance->graph->vector_graphics_for_code_point(id);
    return luaPushString(L, result);
  }

  static int DictSearch_radical_list_for_code_point(lua_State *L)
  {
    RECORD_CALL();
    checkDictSearchInstance();
    uint32_t cp = luaL_checkinteger(L, -1);
    auto result = instance->graph->radical_list_by_code_point(cp);
    return luaPushVectorString(L, result);
  }

  static const luaL_Reg DictSearchMethodsLib[] = {
      {"KanjiVectorImageByCP", DictSearch_vector_graphics_for_code_point},
      {"KanjiRadicalListByCP", DictSearch_radical_list_for_code_point},
      {nullptr, nullptr}};

  void registerKanjiVgSearch(lua_State *L)
  {
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "GraphicsSearch");
    // Note: lua_setglobal already pops the table
  }
}
