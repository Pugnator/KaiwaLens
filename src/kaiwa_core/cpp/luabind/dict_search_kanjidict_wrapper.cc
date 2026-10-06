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

// Binding for id_by_dialect method
static int32_t DictSearch_all_ids(lua_State *L)
{
    RECORD_CALL();

    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->all_ids();
    return luaPushVectorInt(L, result);
}

// Binding for id_by_dialect method
static int32_t DictSearch_ids_by_grade(lua_State *L)
{
    RECORD_CALL();
    auto grade = luaCheckInteger<uint32_t>(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_by_grade(grade);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_dialect method
static int32_t DictSearch_ids_by_freq(lua_State *L)
{
    RECORD_CALL();
    auto freq = luaCheckInteger<uint32_t>(L, -2);
    auto range = luaCheckInteger<uint32_t>(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_by_freq(freq, range);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_ids_in_string(lua_State *L)
{
    RECORD_CALL();
    const char *string = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_in_string(string);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_ids_by_jlpt(lua_State *L)
{
    RECORD_CALL();
    auto jlpt = luaCheckInteger<uint32_t>(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_by_jlpt(jlpt);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_ids_by_stroke_number(lua_State *L)
{
    RECORD_CALL();
    auto strokesNum = luaCheckInteger<uint32_t>(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->kanjidict->ids_by_stroke_number(strokesNum);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_id_by_literal(lua_State *L)
{
    RECORD_CALL();
    auto literal = luaCheckInteger<uint32_t>(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->id_by_literal(literal);
    lua_pushinteger(L, result);
    return 1;
}

static int32_t DictSearch_id_by_literalStr(lua_State *L)
{
    RECORD_CALL();
    const char *literal = luaL_checkstring(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->id_by_literal(literal);
    lua_pushinteger(L, result);
    return 1;
}

static int32_t DictSearch_id_by_code_point(lua_State *L)
{
    RECORD_CALL();
    auto codepoint = luaCheckInteger<uint32_t>(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->id_by_code_point(codepoint);
    lua_pushinteger(L, result);
    return 1;
}

static int32_t DictSearch_stroke_number_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->stroke_number_by_id(id);
    lua_pushinteger(L, result);
    return 1;
}

static int32_t DictSearch_jlpt_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->jlpt_by_id(id);
    lua_pushinteger(L, result);
    return 1;
}

static int32_t DictSearch_grade_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->grade_by_id(id);
    lua_pushinteger(L, result);
    return 1;
}

static int32_t DictSearch_freq_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    uint32_t result = getDictSearchInstance()->kanjidict->freq_by_id(id);
    lua_pushinteger(L, result);
    return 1;
}

static int32_t DictSearch_literal_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->kanjidict->literal_by_id(id);
    return luaPushString(L, result);
}

static int32_t DictSearch_kun_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->kanjidict->kun_by_id(id);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_on_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->kanjidict->on_by_id(id);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_meaning_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->kanjidict->meaning_by_id(id);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_nanori_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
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