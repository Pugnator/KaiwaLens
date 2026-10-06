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

static int32_t DictSearch_jlpt_get_words(lua_State *L)
{
    RECORD_CALL();

    auto level = luaCheckInteger<uint32_t>(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->jlpt->get_words(level);
    LOG_DEBUG("Found {} words for JLPT level {}\n", result.size(), level);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_jlpt_get_voiced_words(lua_State *L)
{
    RECORD_CALL();

    auto level = luaCheckInteger<uint32_t>(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->jlpt->get_voiced_words(level);
    LOG_DEBUG("Found {} words for JLPT level {}\n", result.size(), level);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_get_word_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    std::string result = getDictSearchInstance()->jlpt->get_word_by_id(id);
    LOG_DEBUG("Found word for JLPT id {}\n", id);
    return luaPushString(L, result);
}

static int32_t DictSearch_get_id_by_word(lua_State *L)
{
    RECORD_CALL();

    std::string word = luaL_checkstring(L, -1);
    uint32_t id = getDictSearchInstance()->jlpt->get_id_by_word(word);
    LOG_DEBUG("Found word for JLPT id {}\n", id);
    lua_pushinteger(L, id);
    return 1;
}

static const luaL_Reg DictSearchMethodsLib[] = {{"jlptWordList", DictSearch_jlpt_get_words},
                                                {"jlptVoicedWordList", DictSearch_jlpt_get_voiced_words},
                                                {"jlptWordById", DictSearch_get_word_by_id},
                                                {"jlptIdByWord", DictSearch_get_id_by_word},
                                                {nullptr, nullptr}};

void registerJlptSearch(lua_State *L)
{
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "JlptSearch");
    // Note: lua_setglobal already pops the table
}
} // namespace LuaScripting