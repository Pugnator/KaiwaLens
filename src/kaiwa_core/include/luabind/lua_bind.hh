#pragma once
#include <lua.hpp>
#include <array>
#include <vector>
#include <string>
#include <cstdint>
#include <functional>
#include <map>
#include <utility>

#define LSTRING (&lua_isstring)
#define LINT (&lua_isnumber)
#define LUSER (&lua_islightuserdata)
#define LTABLE (&lua_istable)
#define LNONE (nullptr)

#define LUA_REGISTER_FUNCTION(ctx, funcName, cFunc)                                                                    \
    lua_pushcfunction(ctx, cFunc);                                                                                     \
    lua_setglobal(ctx, funcName);

#define LUA_REGISTER_METHOD(ctx, methodName, cFunc)                                                                    \
    lua_pushcfunction(ctx, cFunc);                                                                                     \
    lua_setfield(ctx, -2, methodName);

using luaBindFunc = struct
{
    const char *lua_func_name;
    int32_t (*lua_c_api)(lua_State *);
    std::array<int32_t (*)(lua_State *, int32_t), 16> args;
};

namespace LuaScripting
{
bool preloadModule(lua_State *L, const std::string &moduleName);
std::string loadBytecodeFromResource(const std::string &resourceName);

std::vector<char32_t> luaPopChar32Array(lua_State *L, int32_t argPosition = 1);
std::u32string luaPopU32String(lua_State *L, int32_t argPosition = 1);
std::string luaPopString(lua_State *L, int32_t argPosition = 1);
int32_t luaPushU32String(lua_State *L, const std::u32string &str);
int32_t luaPushString(lua_State *L, const std::string &str);
int32_t luaPushVectorInt(lua_State *L, const std::vector<uint32_t> &vec);
int32_t luaPushVectorString32(lua_State *L, const std::vector<std::u32string> &vec);
int32_t luaPushVectorString(lua_State *L, const std::vector<std::string> &vec);
int32_t luaPushMapStringInt(lua_State *L, const std::map<std::string, int32_t, std::less<>> &map);

/// luaL_checkinteger narrowed to T. A value outside T is an argument error,
/// as a non-integer is, not a wrapped value: -1 would be id 4294967295,
/// and 2^32 + 5 would be id 5 - another row.
template <typename T> T luaCheckInteger(lua_State *L, int32_t arg)
{
    const lua_Integer value = luaL_checkinteger(L, arg);
    if (!std::in_range<T>(value))
    {
        luaL_argerror(L, arg, "integer out of range");
    }
    return static_cast<T>(value);
}

void registerDictManagement(lua_State *ctx);
void registerKanaProcessor(lua_State *ctx);
void registerDictSearch(lua_State *ctx);
void registerKanjiSearch(lua_State *L);
void registerJlptSearch(lua_State *L);
void registerExamplesSearch(lua_State *L);
void registerKanjiVgSearch(lua_State *L);
void registerSynonymsSearch(lua_State *L);
void registerUnidicSearch(lua_State *L);
void registerTokenizer(lua_State *L);
void registerMorph(lua_State *L);

void registerUserNotes(lua_State *L);
void registerNotes(lua_State *L);
void registerSettings(lua_State *L);
void registerUnicode(lua_State *L);
void registerGrammar(lua_State *L);
void registerScriptUtilities(lua_State *L);
/// Reads Windows' two voice stores and asks Windows to change them
/// (spec 022 US5). Policy lives in the SpeechVoice Lua module.
void registerSpeechHost(lua_State *L);
/// SimilarKanji.find(kanji, limit): the card's look-alikes (spec 011 D001).
void registerSimilarKanji(lua_State *L);
/// KnownWords.set(), contains(word), refresh(), size(): the learner's known words (spec 032 T059).
void registerKnownWords(lua_State *L);
} // namespace LuaScripting
