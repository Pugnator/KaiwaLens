/**
 * @file parts_of_speech.cc
 * @brief Bridge to the Lua PartsOfSpeech module (AGENTS.md: all language
 *        rules go through Lua). Was word_analyzer.cc's normalizePosFromJmdict
 *        and normalizePosFromUniDic until spec 032 T049.
 */

#include "nihongo/grammar/parts_of_speech.hh"

#include "luabind/lua_context.hh"
#include "luabind/lua_facade.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <cstdint>

namespace Grammar::PartsOfSpeech
{
namespace
{
constexpr const char *kModule = "PartsOfSpeech";

template <typename... Args> std::string callForString(const char *function, const std::string &fallback, Args &&...args)
{
    try
    {
        LuaScripting::LuaTableFacade facade(kModule);
        return facade.callFunction<std::string>(function, std::forward<Args>(args)...);
    }
    catch (const LuaScripting::LuaException &e)
    {
        LOG_DEBUG("PartsOfSpeech.{}: {}\n", function, e.what());
    }
    return fallback;
}

std::string fieldString(lua_State *L, int32_t index, const char *field)
{
    std::string result;
    lua_getfield(L, index, field);
    if (lua_type(L, -1) == LUA_TSTRING)
    {
        size_t len = 0;
        const char *value = lua_tolstring(L, -1, &len);
        result.assign(value, len);
    }
    lua_pop(L, 1);
    return result;
}
} // namespace

std::string fromJmdict(const std::string &posText)
{
    RECORD_CALL();
    return callForString("fromJmdict", posText.empty() ? std::string("Unknown") : posText, posText);
}

std::string fromUnidic(const std::string &pos1, const std::string &conjugationType, const std::string &lemma)
{
    RECORD_CALL();
    return callForString("fromUnidic", pos1, pos1, conjugationType, lemma);
}

Comparison compare(const std::vector<std::string> &jmdictTexts, const std::vector<Morpheme> &morphemes)
{
    RECORD_CALL();
    Comparison result;
    LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    if (L == nullptr)
    {
        return result;
    }
    const int32_t top = lua_gettop(L);
    // The facade passes only scalars; compare takes a list, so the call is
    // made here: require, then PartsOfSpeech.compare(texts, morphemes).
    lua_getglobal(L, "require");
    lua_pushstring(L, kModule);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK || !lua_istable(L, -1))
    {
        LOG_DEBUG("PartsOfSpeech: {}\n", lua_isstring(L, -1) ? lua_tostring(L, -1) : "not a table");
        lua_settop(L, top);
        return result;
    }
    lua_getfield(L, -1, "compare");
    lua_createtable(L, static_cast<int32_t>(jmdictTexts.size()), 0);
    for (std::size_t i = 0; i < jmdictTexts.size(); ++i)
    {
        lua_pushlstring(L, jmdictTexts[i].data(), jmdictTexts[i].size());
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    lua_createtable(L, static_cast<int32_t>(morphemes.size()), 0);
    for (std::size_t i = 0; i < morphemes.size(); ++i)
    {
        const Morpheme &m = morphemes[i];
        lua_createtable(L, 0, 4);
        lua_pushlstring(L, m.pos1.data(), m.pos1.size());
        lua_setfield(L, -2, "pos1");
        lua_pushlstring(L, m.conjugationType.data(), m.conjugationType.size());
        lua_setfield(L, -2, "conjugationType");
        lua_pushlstring(L, m.conjugationForm.data(), m.conjugationForm.size());
        lua_setfield(L, -2, "conjugationForm");
        lua_pushlstring(L, m.lemma.data(), m.lemma.size());
        lua_setfield(L, -2, "lemma");
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    if (lua_pcall(L, 2, 1, 0) == LUA_OK && lua_istable(L, -1))
    {
        const int32_t index = lua_gettop(L);
        lua_getfield(L, index, "agree");
        result.agree = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        result.jmdict = fieldString(L, index, "jmdict");
        result.unidic = fieldString(L, index, "unidic");
    }
    else
    {
        LOG_DEBUG("PartsOfSpeech.compare: {}\n", lua_isstring(L, -1) ? lua_tostring(L, -1) : "not a table");
    }
    lua_settop(L, top);
    return result;
}
} // namespace Grammar::PartsOfSpeech
