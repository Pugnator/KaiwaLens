#include "kaiwalens.hpp"
#include "nihongo/unicode_convert.hpp"
#include "luabind/lua_bind.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
  namespace
  {
    void pushCodePoints(lua_State *L, const std::u32string &value)
    {
      lua_newtable(L);
      int index = 1;
      for (char32_t codepoint : value)
      {
        lua_pushinteger(L, static_cast<lua_Integer>(codepoint));
        lua_seti(L, -2, index);
        ++index;
      }
    }

    std::u32string buildCodePoints(lua_State *L, int index)
    {
      std::u32string buffer;
      size_t length = lua_rawlen(L, index);
      buffer.reserve(length);
      for (size_t i = 1; i <= length; ++i)
      {
        lua_geti(L, index, static_cast<lua_Integer>(i));
        lua_Integer value = luaL_checkinteger(L, -1);
        lua_pop(L, 1);
        buffer.push_back(static_cast<char32_t>(value));
      }
      return buffer;
    }

    std::u16string buildUtf16String(lua_State *L, int index)
    {
      std::u16string buffer;
      size_t length = lua_rawlen(L, index);
      buffer.reserve(length);
      for (size_t i = 1; i <= length; ++i)
      {
        lua_geti(L, index, static_cast<lua_Integer>(i));
        lua_Integer value = luaL_checkinteger(L, -1);
        lua_pop(L, 1);
        buffer.push_back(static_cast<char16_t>(value));
      }
      return buffer;
    }
  }

  static int Unicode_toUTF32(lua_State *L)
  {
    RECORD_CALL();

    if (lua_type(L, 1) == LUA_TSTRING)
    {
      size_t len = 0;
      const char *text = luaL_checklstring(L, 1, &len);
      auto result = UnicodeConvert::toUTF32(std::string(text, len));
      pushCodePoints(L, result);
      return 1;
    }

    if (lua_type(L, 1) == LUA_TTABLE)
    {
      auto utf16String = buildUtf16String(L, 1);
      bool ok = true;
      auto result = UnicodeConvert::detail::utf16ToUtf32(utf16String, &ok);
      if (!ok)
      {
        return luaL_error(L, "Unicode.toUTF32 received invalid UTF-16 data");
      }
      pushCodePoints(L, result);
      return 1;
    }

    return luaL_error(L, "Unicode.toUTF32 expects a UTF-8 string or an array of UTF-16 code units");
  }

  static int Unicode_fromUTF32(lua_State *L)
  {
    RECORD_CALL();

    if (lua_type(L, 1) != LUA_TTABLE)
    {
      return luaL_error(L, "Unicode.fromUTF32 expects an array of code points");
    }

    auto codepoints = buildCodePoints(L, 1);
    std::string result = UnicodeConvert::fromUTF32(codepoints);
    lua_pushlstring(L, result.c_str(), result.size());
    return 1;
  }

  void registerUnicode(lua_State *L)
  {
    static const luaL_Reg unicodeLib[] = {
        {"toUTF32", Unicode_toUTF32},
        {"fromUTF32", Unicode_fromUTF32},
        {nullptr, nullptr}};

    luaL_newlib(L, unicodeLib);
    lua_setglobal(L, "Unicode");
    // Note: lua_setglobal already pops the table
  }
}
