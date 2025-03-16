#include <lua.hpp>
#include "kana_proc.hpp"
#include "logger/log.hpp"
#include "luabind/lua_bind.hpp"
#include "dict_search.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
  static int l_isJCommonKanji(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isJCommonKanji(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isJRareKanji(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isJRareKanji(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isJKanji(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isJKanji(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isJKatakana(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isJKatakana(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isJHiragana(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isJHiragana(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isJPunctuation(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isJPunctuation(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isLPunctuation(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isLatinPunctuation(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isCyrillic(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isCyrillic(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isLatin(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isLatin(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isEndsWithA(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isEndsWithA(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isEndsWithI(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isEndsWithI(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isEndsWithU(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isEndsWithU(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isEndsWithE(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isEndsWithE(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_isEndsWithO(lua_State *L)
  {
    RECORD_CALL();
    char32_t character = static_cast<char32_t>(luaL_checkinteger(L, 1));
    bool result = KanaProc::isEndsWithO(character);
    lua_pushboolean(L, result);
    return 1;
  }

  static int l_toRomaji_string(lua_State *L)
  {
    RECORD_CALL();
    std::string input = luaL_checkstring(L, 1);
    int mode = luaL_checkinteger(L, 2);
    std::string result = KanaProc::toRomaji(input, static_cast<KanaProc::RomanizationType>(mode));
    luaPushString(L, result);
    return 1;
  }

  static int l_toKiriji_string(lua_State *L)
  {
    RECORD_CALL();
    std::string input = luaL_checkstring(L, 1);
    std::string result = KanaProc::toKiriji(input);
    luaPushString(L, result);
    return 1;
  }

  static int l_fromRomaji_string(lua_State *L)
  {
    RECORD_CALL();
    std::string input = luaL_checkstring(L, 1);
    bool toKatakana = false;
    if (lua_gettop(L) >= 2 && lua_isboolean(L, 2))
    {
      toKatakana = static_cast<bool>(lua_toboolean(L, 2));
    }
    std::string result = KanaProc::fromRomaji(input, toKatakana ? KanaProc::KanaType::Katakana : KanaProc::KanaType::Hiragana);
    luaPushString(L, result);
    return 1;
  }

  static int l_fromKiriji_string(lua_State *L)
  {
    RECORD_CALL();
    std::string input = luaL_checkstring(L, 1);
    bool toKatakana = false;
    if (lua_gettop(L) >= 2 && lua_isboolean(L, 2))
    {
      toKatakana = static_cast<bool>(lua_toboolean(L, 2));
    }
    std::string result = KanaProc::fromKiriji(input, toKatakana ? KanaProc::KanaType::Katakana : KanaProc::KanaType::Hiragana);
    luaPushString(L, result);
    return 1;
  }

  static int l_katakanaToHiragana_string(lua_State *L)
  {
    RECORD_CALL();
    std::string input = luaL_checkstring(L, 1);
    std::string result = KanaProc::katakanaToHiragana(input);
    luaPushString(L, result);
    return 1;
  }

  static int l_hiraganaToKatakana_string(lua_State *L)
  {
    RECORD_CALL();
    std::string input = luaL_checkstring(L, 1);
    std::string result = KanaProc::hiraganaToKatakana(input);
    luaPushString(L, result);
    return 1;
  }

  static int l_generateKanaString_string(lua_State *L)
  {
    RECORD_CALL();
    unsigned len = luaL_checkinteger(L, 1);
    float hiraganaPercentage = 0.5f;
    if (lua_gettop(L) >= 2 && lua_isnumber(L, 2))
    {
      hiraganaPercentage = static_cast<float>(lua_tonumber(L, 2));
    }
    std::string result = KanaProc::generateKanaString(len, hiraganaPercentage);
    luaPushString(L, result);
    return 1;
  }

  static int l_generateRomajiString_string(lua_State *L)
  {
    RECORD_CALL();
    unsigned len = luaL_checkinteger(L, 1);
    std::string result = KanaProc::generateRomajiString(len);
    luaPushString(L, result);
    return 1;
  }

  static int l_generateKirijiString_string(lua_State *L)
  {
    RECORD_CALL();
    unsigned len = luaL_checkinteger(L, 1);
    std::string result = KanaProc::generateKirijiString(len);
    luaPushString(L, result);
    return 1;
  }

  static int exposeRomanizationTypes(lua_State *L)
  {
    RECORD_CALL();
    lua_newtable(L);

    // Add enum values to the table
    lua_pushinteger(L, static_cast<int>(KanaProc::RomanizationType::Hepburn));
    lua_setfield(L, -2, "Hepburn");

    lua_pushinteger(L, static_cast<int>(KanaProc::RomanizationType::KunreiShiki));
    lua_setfield(L, -2, "Kunrei");

    lua_pushinteger(L, static_cast<int>(KanaProc::RomanizationType::NihonShiki));
    lua_setfield(L, -2, "Nihon");

    lua_pushinteger(L, static_cast<int>(KanaProc::RomanizationType::Waapuro));
    lua_setfield(L, -2, "Waapuro");

    return 1; // Return the table
  }

  void registerKanaProcessor(lua_State *ctx)
  {    
    LUA_REGISTER_FUNCTION(ctx, "isJCommonKanji", l_isJCommonKanji);
    LUA_REGISTER_FUNCTION(ctx, "isJRareKanji", l_isJRareKanji);
    LUA_REGISTER_FUNCTION(ctx, "isJKanji", l_isJKanji);    
    LUA_REGISTER_FUNCTION(ctx, "isJKatakana", l_isJKatakana);
    LUA_REGISTER_FUNCTION(ctx, "isJHiragana", l_isJHiragana);
    LUA_REGISTER_FUNCTION(ctx, "isJPunctuation", l_isJPunctuation);
    LUA_REGISTER_FUNCTION(ctx, "isLPunctuation", l_isLPunctuation);
    LUA_REGISTER_FUNCTION(ctx, "isCyrillic", l_isCyrillic);
    LUA_REGISTER_FUNCTION(ctx, "isLatin", l_isLatin);
    LUA_REGISTER_FUNCTION(ctx, "isEndsWithA", l_isEndsWithA);
    LUA_REGISTER_FUNCTION(ctx, "isEndsWithI", l_isEndsWithI);
    LUA_REGISTER_FUNCTION(ctx, "isEndsWithU", l_isEndsWithU);
    LUA_REGISTER_FUNCTION(ctx, "isEndsWithE", l_isEndsWithE);
    LUA_REGISTER_FUNCTION(ctx, "isEndsWithO", l_isEndsWithO);

    LUA_REGISTER_FUNCTION(ctx, "toRomaji", l_toRomaji_string);
    LUA_REGISTER_FUNCTION(ctx, "fromRomaji", l_fromRomaji_string);
    LUA_REGISTER_FUNCTION(ctx, "toKiriji", l_toKiriji_string);
    LUA_REGISTER_FUNCTION(ctx, "fromKiriji", l_fromKiriji_string);
    LUA_REGISTER_FUNCTION(ctx, "katakanaToHiragana", l_katakanaToHiragana_string);
    LUA_REGISTER_FUNCTION(ctx, "hiraganaToKatakana", l_hiraganaToKatakana_string);

    LUA_REGISTER_FUNCTION(ctx, "generateKanaString", l_generateKanaString_string);
    LUA_REGISTER_FUNCTION(ctx, "generateRomajiString", l_generateRomajiString_string);
    LUA_REGISTER_FUNCTION(ctx, "generateKirijiString", l_generateKirijiString_string);

    LUA_REGISTER_FUNCTION(ctx, "RomanizationTypes", exposeRomanizationTypes);
  }
}