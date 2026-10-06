#include <cstdint>
#include <lua.hpp>
#include "dict_mgmt.hh"
#include <luabind/lua_bind.hh>
#include "metrics/profiler.hh"

namespace LuaScripting
{
static int32_t DictMgmt_updateDatabases(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::updateDatabases();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_removeDictionaries(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::removeDictionaries();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_reindexDatabases(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::reindexDatabases();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_cancelUpdate(lua_State *L)
{
    (void)L;
    RECORD_CALL();
    DictManagement::cancelUpdate();
    return 0;
}

static int32_t DictMgmt_isUpdateCancelled(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isUpdateCancelled();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_updateKanji(lua_State *L)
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

static int32_t DictMgmt_updateKanjiVG(lua_State *L)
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

static int32_t DictMgmt_updateJmDict(lua_State *L)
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

static int32_t DictMgmt_updateTatoebaDict(lua_State *L)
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

static int32_t DictMgmt_updateTatoebaAudio(lua_State *L)
{
    RECORD_CALL();
    bool force = false;
    if (lua_isboolean(L, -1))
    {
        force = lua_toboolean(L, -1);
    }
    bool result = DictManagement::updateTatoebaAudio(force);
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_updateJLPTdict(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::updateJLPTdict();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_updateWordNetSynonyms(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::updateWordNetSynonyms();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_updateWordNetSynDict(lua_State *L)
{
    return DictMgmt_updateWordNetSynonyms(L);
}

static int32_t DictMgmt_updateUniDic(lua_State *L)
{
    RECORD_CALL();
    bool force = false;
    if (lua_isboolean(L, -1))
    {
        force = lua_toboolean(L, -1);
    }
    bool result = DictManagement::updateUniDic(force);
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_updateOneDictionary(lua_State *L)
{
    RECORD_CALL();
    const char *dictName = luaL_checkstring(L, 1);
    bool force = false;
    if (lua_gettop(L) >= 2 && lua_isboolean(L, 2))
    {
        force = lua_toboolean(L, 2);
    }
    bool result = DictManagement::updateOneDictionary(dictName, force);
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_isKanjiEmpty(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isKanjiEmpty();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_isKanjiVGEmpty(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isKanjiVGEmpty();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_isJmDictEmpty(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isJmDictEmpty();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_isTatoebaDictEmpty(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isTatoebaDictEmpty();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_isTatoebaAudioEmpty(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isTatoebaAudioEmpty();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_isJLPTdictEmpty(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isJLPTdictEmpty();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_isUniDicEmpty(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isUniDicEmpty();
    lua_pushboolean(L, result);
    return 1;
}

static int32_t DictMgmt_isWordNetSynonymsEmpty(lua_State *L)
{
    RECORD_CALL();
    bool result = DictManagement::isWordNetSynonymsEmpty();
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
    LUA_REGISTER_FUNCTION(ctx, "updateTatoebaAudio", DictMgmt_updateTatoebaAudio)
    LUA_REGISTER_FUNCTION(ctx, "updateTatoebaDict", DictMgmt_updateTatoebaDict)
    LUA_REGISTER_FUNCTION(ctx, "updateJLPTdict", DictMgmt_updateJLPTdict)
    LUA_REGISTER_FUNCTION(ctx, "updateWordNetSynonyms", DictMgmt_updateWordNetSynonyms)
    LUA_REGISTER_FUNCTION(ctx, "updateWordNetSynDict", DictMgmt_updateWordNetSynonyms)
    LUA_REGISTER_FUNCTION(ctx, "updateUniDic", DictMgmt_updateUniDic)
    LUA_REGISTER_FUNCTION(ctx, "updateOneDictionary", DictMgmt_updateOneDictionary)
    LUA_REGISTER_FUNCTION(ctx, "updateWordNetSynDict", DictMgmt_updateWordNetSynDict)
    LUA_REGISTER_FUNCTION(ctx, "isKanjiEmpty", DictMgmt_isKanjiEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isKanjiVGEmpty", DictMgmt_isKanjiVGEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isJmDictEmpty", DictMgmt_isJmDictEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isTatoebaAudioEmpty", DictMgmt_isTatoebaAudioEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isTatoebaDictEmpty", DictMgmt_isTatoebaDictEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isUniDicEmpty", DictMgmt_isUniDicEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isWordNetSynonymsEmpty", DictMgmt_isWordNetSynonymsEmpty)
    LUA_REGISTER_FUNCTION(ctx, "isJLPTdictEmpty", DictMgmt_isJLPTdictEmpty)
}
} // namespace LuaScripting