#include <lua.hpp>
#include "dict_mgmt.hpp"
#include "luabind/lua_bind.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
  static int DictMgmt_updateDatabases(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::updateDatabases();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_removeDictionaries(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::removeDictionaries();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_reindexDatabases(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::reindexDatabases();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_cancelUpdate(lua_State *L)
  {
    RECORD_CALL();
    DictManagement::cancelUpdate();
    return 0;
  }

  static int DictMgmt_isUpdateCancelled(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::isUpdateCancelled();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_updateKanji(lua_State *L)
  {
    RECORD_CALL();
    bool force = false;
    if (lua_isboolean(L, -1))
    {
      force = lua_toboolean(L, -1);
    }
    bool result = DictManagement::updateKanji(force);
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_updateKanjiVG(lua_State *L)
  {
    RECORD_CALL();
    bool force = false;
    if (lua_isboolean(L, -1))
    {
      force = lua_toboolean(L, -1);
    }
    bool result = DictManagement::updateKanjiVG(force);
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_updateJmDict(lua_State *L)
  {
    RECORD_CALL();
    bool force = false;
    if (lua_isboolean(L, -1))
    {
      force = lua_toboolean(L, -1);
    }
    bool result = DictManagement::updateJmDict(force);
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_updateTatoebaDict(lua_State *L)
  {
    RECORD_CALL();
    bool force = false;
    if (lua_isboolean(L, -1))
    {
      force = lua_toboolean(L, -1);
    }

    bool result = DictManagement::updateTatoebaDict(force);
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_updateJLPTdict(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::updateJLPTdict();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_updateWordNetSynDict(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::updateWordNetSynonyms();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_isKanjiEmpty(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::isKanjiEmpty();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_isKanjiVGEmpty(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::isKanjiVGEmpty();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_isJmDictEmpty(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::isJmDictEmpty();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_isTatoebaDictEmpty(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::isTatoebaDictEmpty();
    lua_pushboolean(L, result);
    return 1;
  }

  static int DictMgmt_isJLPTdictEmpty(lua_State *L)
  {
    RECORD_CALL();
    bool result = DictManagement::isJLPTdictEmpty();
    lua_pushboolean(L, result);
    return 1;
  }

  void registerDictManagement(lua_State *ctx)
  {
    LUA_REGISTER_FUNCTION(ctx, "updateDatabases", DictMgmt_updateDatabases)
    LUA_REGISTER_FUNCTION(ctx, "reindexDatabases", DictMgmt_reindexDatabases)
  LUA_REGISTER_FUNCTION(ctx, "cancelUpdate", DictMgmt_cancelUpdate)
  LUA_REGISTER_FUNCTION(ctx, "isUpdateCancelled", DictMgmt_isUpdateCancelled)
    LUA_REGISTER_FUNCTION(ctx, "removeDictionaries", DictMgmt_removeDictionaries)
    LUA_REGISTER_FUNCTION(ctx, "updateKanji", DictMgmt_updateKanji)
    LUA_REGISTER_FUNCTION(ctx, "updateKanjiVG", DictMgmt_updateKanjiVG)
    LUA_REGISTER_FUNCTION(ctx, "updateJmDict", DictMgmt_updateJmDict)
    LUA_REGISTER_FUNCTION(ctx, "updateTatoebaDict", DictMgmt_updateTatoebaDict)
    LUA_REGISTER_FUNCTION(ctx, "updateJLPTdict", DictMgmt_updateJLPTdict)
    LUA_REGISTER_FUNCTION(ctx, "updateWordNetSynDict", DictMgmt_updateWordNetSynDict)
    LUA_REGISTER_FUNCTION(ctx, "isKanjiEmpty", DictMgmt_isKanjiEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isKanjiVGEmpty", DictMgmt_isKanjiVGEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isJmDictEmpty", DictMgmt_isJmDictEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isTatoebaDictEmpty", DictMgmt_isTatoebaDictEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isJLPTdictEmpty", DictMgmt_isJLPTdictEmpty)
  }
} // namespace LuaScripting