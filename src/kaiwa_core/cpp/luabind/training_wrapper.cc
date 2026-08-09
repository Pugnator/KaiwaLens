#include "kaiwalens.hpp"
#include "luabind/lua_bind.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
namespace
{
constexpr const char *JLPT_TRAINING_METATABLE = "Kaiwa.JlptTraining";

Training::JlptTraining *checkTraining(lua_State *L)
{
    auto *raw = luaL_checkudata(L, 1, JLPT_TRAINING_METATABLE);
    if (!raw)
    {
        luaL_error(L, "Invalid JlptTraining userdata");
        return nullptr;
    }
    auto **ud = static_cast<Training::JlptTraining **>(raw); // NOSONAR — raw proven non-null by guard above
    if (!ud || !*ud)
    {
        luaL_error(L, "Invalid JlptTraining userdata (null object)");
        return nullptr;
    }
    return *ud;
}

void pushString(lua_State *L, const std::string &value)
{
    lua_pushlstring(L, value.c_str(), value.size());
}

void pushUint(lua_State *L, uint64_t value)
{
    lua_pushinteger(L, static_cast<lua_Integer>(value));
}
} // namespace

static int JlptTraining_new(lua_State *L)
{
    RECORD_CALL();
    uint32_t level = 0;
    if (lua_gettop(L) >= 1)
    {
        level = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    }

    auto **ud = static_cast<Training::JlptTraining **>(lua_newuserdatauv(L, sizeof(Training::JlptTraining *), 0));
    try
    {
        *ud = new Training::JlptTraining(level);
    }
    catch (const std::exception &e) // NOSONAR — Lua VM boundary
    {
        *ud = nullptr;
        return luaL_error(L, "Failed to create JlptTraining instance: %s", e.what());
    }

    luaL_getmetatable(L, JLPT_TRAINING_METATABLE);
    lua_setmetatable(L, -2);
    return 1;
}

static int JlptTraining_gc(lua_State *L)
{
    RECORD_CALL();
    if (auto **ud = static_cast<Training::JlptTraining **>(luaL_checkudata(L, 1, JLPT_TRAINING_METATABLE)); ud && *ud)
    {
        delete *ud;
        *ud = nullptr;
    }
    return 0;
}

static int JlptTraining_getRandomWord(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    pushString(L, self->getRandomWord());
    return 1;
}

static int JlptTraining_getRandomKanaWord(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    auto len = static_cast<uint32_t>(luaL_checkinteger(L, 2));
    float ratio = 0.5f;
    if (lua_gettop(L) >= 3 && lua_isnumber(L, 3))
    {
        ratio = static_cast<float>(lua_tonumber(L, 3));
    }
    pushString(L, self->getRandomKanaWord(len, ratio));
    return 1;
}

static int JlptTraining_getRandomRomajiWord(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    auto len = static_cast<uint32_t>(luaL_checkinteger(L, 2));
    pushString(L, self->getRandomRomajiWord(len));
    return 1;
}

static int JlptTraining_getRandomKirijiWord(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    auto len = static_cast<uint32_t>(luaL_checkinteger(L, 2));
    pushString(L, self->getRandomKirijiWord(len));
    return 1;
}

static int JlptTraining_getRandomExampleForWord(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    const char *word = luaL_checkstring(L, 2);
    pushString(L, self->getRandomExampleForWord(word));
    return 1;
}

static int JlptTraining_getRandomExampleIDForLevel(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    pushUint(L, self->getRandomExampleIDForLevel());
    return 1;
}

static int JlptTraining_getRandomAudioExampleIDForLevel(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    pushUint(L, self->getRandomAudioExampleIDForLevel());
    return 1;
}

static int JlptTraining_getRandomCounterSuffix(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    pushUint(L, self->getRandomCounterSuffix());
    return 1;
}

static int JlptTraining_getCounterDescription(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    auto id = static_cast<uint32_t>(luaL_checkinteger(L, 2));
    auto result = self->getCounterDescription(id);
    return luaPushVectorString(L, result);
}

static int JlptTraining_getRandomNumber(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    pushUint(L, self->getRandomNumber());
    return 1;
}

static int JlptTraining_getNumberString(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    auto number = static_cast<uint64_t>(luaL_checkinteger(L, 2));
    pushString(L, self->getNumberString(number));
    return 1;
}

static int JlptTraining_getNumberFromKanjiString(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    const char *value = luaL_checkstring(L, 2);
    pushUint(L, self->getNumberFromKanjiString(value));
    return 1;
}

static int JlptTraining_getRandomTranslation(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    uint32_t count = 4;
    if (lua_gettop(L) >= 2 && lua_isinteger(L, 2))
    {
        count = static_cast<uint32_t>(lua_tointeger(L, 2));
    }
    auto result = self->getRandomTranslation(count);
    return luaPushVectorString(L, result);
}

static int JlptTraining_getExamplesForWord(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    const char *word = luaL_checkstring(L, 2);
    auto result = self->getExamplesForWord(word);
    return luaPushVectorString(L, result);
}

static int JlptTraining_getWordTranslations(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    const char *word = luaL_checkstring(L, 2);
    auto result = self->getWordTranslations(word);
    return luaPushVectorString(L, result);
}

static int JlptTraining_getWordReadings(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    const char *word = luaL_checkstring(L, 2);
    auto result = self->getWordReadings(word);
    return luaPushVectorString(L, result);
}

static int JlptTraining_prepareQuizTranslationsForWord(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    const char *word = luaL_checkstring(L, 2);
    uint32_t count = 4;
    if (lua_gettop(L) >= 3 && lua_isinteger(L, 3))
    {
        count = static_cast<uint32_t>(lua_tointeger(L, 3));
    }
    auto result = self->prepareQuizTranslationsForWord(word, count);
    return luaPushVectorString(L, result);
}

static int JlptTraining_prepareQuizReadingsForWord(lua_State *L)
{
    RECORD_CALL();
    const auto *self = checkTraining(L);
    const char *word = luaL_checkstring(L, 2);
    uint32_t count = 4;
    if (lua_gettop(L) >= 3 && lua_isinteger(L, 3))
    {
        count = static_cast<uint32_t>(lua_tointeger(L, 3));
    }
    auto result = self->prepareQuizReadingsForWord(word, count);
    return luaPushVectorString(L, result);
}

static const luaL_Reg jlptTrainingMethods[] = {
    {"__gc", JlptTraining_gc},
    {"getRandomWord", JlptTraining_getRandomWord},
    {"getRandomKanaWord", JlptTraining_getRandomKanaWord},
    {"getRandomRomajiWord", JlptTraining_getRandomRomajiWord},
    {"getRandomKirijiWord", JlptTraining_getRandomKirijiWord},
    {"getRandomExampleForWord", JlptTraining_getRandomExampleForWord},
    {"getRandomExampleIDForLevel", JlptTraining_getRandomExampleIDForLevel},
    {"getRandomAudioExampleIDForLevel", JlptTraining_getRandomAudioExampleIDForLevel},
    {"getRandomCounterSuffix", JlptTraining_getRandomCounterSuffix},
    {"getCounterDescription", JlptTraining_getCounterDescription},
    {"getRandomNumber", JlptTraining_getRandomNumber},
    {"getNumberString", JlptTraining_getNumberString},
    {"getNumberFromKanjiString", JlptTraining_getNumberFromKanjiString},
    {"getRandomTranslation", JlptTraining_getRandomTranslation},
    {"getExamplesForWord", JlptTraining_getExamplesForWord},
    {"getWordTranslations", JlptTraining_getWordTranslations},
    {"getWordReadings", JlptTraining_getWordReadings},
    {"prepareQuizTranslationsForWord", JlptTraining_prepareQuizTranslationsForWord},
    {"prepareQuizReadingsForWord", JlptTraining_prepareQuizReadingsForWord},
    {nullptr, nullptr}};

static const luaL_Reg jlptTrainingLib[] = {{"new", JlptTraining_new}, {nullptr, nullptr}};

void registerJlptTraining(lua_State *L)
{
    luaL_newmetatable(L, JLPT_TRAINING_METATABLE);
    luaL_setfuncs(L, jlptTrainingMethods, 0);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    luaL_newlib(L, jlptTrainingLib);
    lua_setglobal(L, "JlptTraining");
    // Note: lua_setglobal already pops the table, don't pop again!
}
} // namespace LuaScripting