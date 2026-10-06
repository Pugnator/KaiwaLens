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

static int32_t DictSearch_vector_graphics_for_code_point(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->graph->vector_graphics_for_code_point(id);
    return luaPushString(L, result);
}

static int32_t DictSearch_radical_list_for_code_point(lua_State *L)
{
    RECORD_CALL();
    auto cp = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->graph->radical_list_by_code_point(cp);
    return luaPushVectorString(L, result);
}

static const luaL_Reg DictSearchMethodsLib[] = {{"KanjiVectorImageByCP", DictSearch_vector_graphics_for_code_point},
                                                {"KanjiRadicalListByCP", DictSearch_radical_list_for_code_point},
                                                {nullptr, nullptr}};

void registerKanjiVgSearch(lua_State *L)
{
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "GraphicsSearch");
    // Note: lua_setglobal already pops the table
}
} // namespace LuaScripting
