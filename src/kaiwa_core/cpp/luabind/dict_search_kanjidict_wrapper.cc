#include <lua.hpp>
#include "dict_search.hpp"
#include <luabind/lua_bind.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
static std::shared_ptr<Search::DictSearch> &getDictSearchInstance()
{
    // Issue #269: one process-wide corpus connection for every binding.
    return Search::DictSearch::sharedInstance();
}

// The function which instantiates userdata, sets the appropriate metatable, and returns it to the Lua environment.
static int DictSearchCreate(lua_State *L)
{
    (void)L;
    RECORD_CALL();
    getDictSearchInstance() = std::make_shared<Search::DictSearch>();
    return 0;
}

// Binding for id_by_dialect method
static int DictSearch_all_ids(lua_State *L)
{
    RECORD_CALL();

    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->all_ids();
    return luaPushVectorInt(L, result);
}

// Binding for id_by_dialect method
static int DictSearch_ids_by_grade(lua_State *L)
{
    RECORD_CALL();
    uint32_t grade = luaL_checkinteger(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_by_grade(grade);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_dialect method
static int DictSearch_ids_by_freq(lua_State *L)
{
    RECORD_CALL();
    uint32_t freq = luaL_checkinteger(L, -2);
    uint32_t range = luaL_checkinteger(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_by_freq(freq, range);
    return luaPushVectorInt(L, result);
}

static int DictSearch_ids_in_string(lua_State *L)
{
    RECORD_CALL();
    const char *string = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_in_string(string);
    return luaPushVectorInt(L, result);
}

static int DictSearch_ids_by_jlpt(lua_State *L)
{
    RECORD_CALL();
    uint32_t jlpt = luaL_checkinteger(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_by_jlpt(jlpt);
    return luaPushVectorInt(L, result);
}

static int DictSearch_ids_by_stroke_number(lua_State *L)
{
    RECORD_CALL();
    uint32_t strokesNum = luaL_checkinteger(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_by_stroke_number(strokesNum);
    return luaPushVectorInt(L, result);
}

static int DictSearch_id_by_literal(lua_State *L)
{
    RECORD_CALL();
    uint32_t literal = luaL_checkinteger(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->id_by_literal(literal);
    lua_pushinteger(L, result);
    return 1;
}

static int DictSearch_id_by_literalStr(lua_State *L)
{
    RECORD_CALL();
    const char *literal = luaL_checkstring(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->id_by_literal(literal);
    lua_pushinteger(L, result);
    return 1;
}

static int DictSearch_id_by_code_point(lua_State *L)
{
    RECORD_CALL();
    uint32_t codepoint = luaL_checkinteger(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->id_by_code_point(codepoint);
    lua_pushinteger(L, result);
    return 1;
}

static int DictSearch_stroke_number_by_id(lua_State *L)
{
    RECORD_CALL();
    uint32_t id = luaL_checkinteger(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->stroke_number_by_id(id);
    lua_pushinteger(L, result);
    return 1;
}

static int DictSearch_jlpt_by_id(lua_State *L)
{
    RECORD_CALL();
    uint32_t id = luaL_checkinteger(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->jlpt_by_id(id);
    lua_pushinteger(L, result);
    return 1;
}

static int DictSearch_grade_by_id(lua_State *L)
{
    RECORD_CALL();
    uint32_t id = luaL_checkinteger(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->grade_by_id(id);
    lua_pushinteger(L, result);
    return 1;
}

static int DictSearch_freq_by_id(lua_State *L)
{
    RECORD_CALL();
    uint32_t id = luaL_checkinteger(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->freq_by_id(id);
    lua_pushinteger(L, result);
    return 1;
}

static int DictSearch_literal_by_id(lua_State *L)
{
    RECORD_CALL();
    uint32_t id = luaL_checkinteger(L, -1);
    auto result = getDictSearchInstance()->kanjidict->literal_by_id(id);
    return luaPushString(L, result);
}

static int DictSearch_kun_by_id(lua_State *L)
{
    RECORD_CALL();

    uint32_t id = luaL_checkinteger(L, -1);
    auto result = getDictSearchInstance()->kanjidict->kun_by_id(id);
    return luaPushVectorString(L, result);
}

static int DictSearch_on_by_id(lua_State *L)
{
    RECORD_CALL();
    uint32_t id = luaL_checkinteger(L, -1);
    auto result = getDictSearchInstance()->kanjidict->on_by_id(id);
    return luaPushVectorString(L, result);
}

static int DictSearch_meaning_by_id(lua_State *L)
{
    RECORD_CALL();
    uint32_t id = luaL_checkinteger(L, -1);
    auto result = getDictSearchInstance()->kanjidict->meaning_by_id(id);
    return luaPushVectorString(L, result);
}

static int DictSearch_nanori_by_id(lua_State *L)
{
    RECORD_CALL();
    uint32_t id = luaL_checkinteger(L, -1);
    auto result = getDictSearchInstance()->kanjidict->nanori_by_id(id);
    return luaPushVectorString(L, result);
}

static const luaL_Reg DictSearchMethodsLib[] = {{"IDs", DictSearch_all_ids},
                                                {"IDsByGrade", DictSearch_ids_by_grade},
                                                {"IDsByFreq", DictSearch_ids_by_freq},
                                                {"IDsInString", DictSearch_ids_in_string},
                                                {"IDsByJLPT", DictSearch_ids_by_jlpt},
                                                {"IDsByStrokeNumber", DictSearch_ids_by_stroke_number},
                                                {"IDbyCodePoint", DictSearch_id_by_code_point},
                                                {"IDbyLiteral", DictSearch_id_by_literal},
                                                {"IDbyLiteralStr", DictSearch_id_by_literalStr},
                                                {"StrokesByID", DictSearch_stroke_number_by_id},
                                                {"JlptByID", DictSearch_jlpt_by_id},
                                                {"GradeByID", DictSearch_grade_by_id},
                                                {"FreqByID", DictSearch_freq_by_id},
                                                {"LiteralByID", DictSearch_literal_by_id},
                                                {"KunByID", DictSearch_kun_by_id},
                                                {"OnByID", DictSearch_on_by_id},
                                                {"MeaningByID", DictSearch_meaning_by_id},
                                                {"NanoriByID", DictSearch_nanori_by_id},
                                                {nullptr, nullptr}};

void registerKanjiSearch(lua_State *L)
{
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "KanjiDictSearch");
    // Note: lua_setglobal already pops the table
}
} // namespace LuaScripting