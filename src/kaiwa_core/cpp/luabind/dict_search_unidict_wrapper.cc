#include "dict_search.hh"
#include "nihongo/unidic_search.hh"
#include <cstdint>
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

// ========================================================================
// Lookup Functions
// ========================================================================

/**
 * @brief Lua binding for UnidicSearch::lookup()
 *
 * Lua usage: local ids = Kaiwa.Unidict_lookup("行く")
 *
 * @param L Lua state with string argument on stack
 * @return Number of return values pushed to Lua stack (1 = array of IDs)
 */
static int32_t DictSearch_UNIDICT_lookup(lua_State *L)
{
    RECORD_CALL();

    if (!lua_isstring(L, -1))
    {
        LOG_INFO("[Lua Error]: Expected string argument. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }

    const char *word = lua_tostring(L, -1);
    LOG_DEBUG("[LUA] Unidict lookup for '{}'\n", word);

    auto result = getDictSearchInstance()->unidict->lookup(word);
    return luaPushVectorInt(L, result);
}

/**
 * @brief Lua binding for UnidicSearch::id_by_surface()
 *
 * Lua usage: local ids = Kaiwa.Unidict_id_by_surface("行った")
 *
 * @param L Lua state with string argument on stack
 * @return Number of return values pushed to Lua stack (1 = array of IDs)
 */
static int32_t DictSearch_UNIDICT_id_by_surface(lua_State *L)
{
    RECORD_CALL();

    const char *word = luaL_checkstring(L, -1);
    LOG_DEBUG("[LUA] Unidict id_by_surface for '{}'\n", word);

    auto result = getDictSearchInstance()->unidict->id_by_surface(word);
    return luaPushVectorInt(L, result);
}

/**
 * @brief Lua binding for UnidicSearch::id_by_lemma()
 *
 * Lua usage: local ids = Kaiwa.Unidict_id_by_lemma("行く")
 *
 * @param L Lua state with string argument on stack
 * @return Number of return values pushed to Lua stack (1 = array of IDs)
 */
static int32_t DictSearch_UNIDICT_id_by_lemma(lua_State *L)
{
    RECORD_CALL();

    const char *word = luaL_checkstring(L, -1);
    LOG_DEBUG("[LUA] Unidict id_by_lemma for '{}'\n", word);

    auto result = getDictSearchInstance()->unidict->id_by_lemma(word);
    return luaPushVectorInt(L, result);
}

// ========================================================================
// Data Accessor Functions
// ========================================================================

/**
 * @brief Lua binding for UnidicSearch::surface_by_id()
 *
 * Lua usage: local surface = Kaiwa.Unidict_surface_by_id(12345)
 *
 * @param L Lua state with integer ID on stack
 * @return Number of return values pushed to Lua stack (1 = string)
 */
static int32_t DictSearch_UNIDICT_surface_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Unidict surface_by_id for ID {}\n", id);

    std::string result = getDictSearchInstance()->unidict->surface_by_id(id);
    lua_pushstring(L, result.c_str());
    return 1;
}

/**
 * @brief Lua binding for UnidicSearch::surface_cost() (issue #322)
 *
 * Lua usage: local cost = UnidicSearch.surfaceCost("行く")  -- 2229, or nil
 *
 * The UniDic emission cost is a corpus-frequency proxy: lower means more
 * likely. Returns nil rather than a sentinel when the surface is unknown, so
 * callers must decide explicitly what an unranked candidate means.
 *
 * @param L Lua state with the surface string on the stack
 * @return 1 (integer cost, or nil)
 */
static int32_t DictSearch_UNIDICT_surface_cost(lua_State *L)
{
    RECORD_CALL();

    const char *surface = luaL_checkstring(L, -1);
    const auto cost = getDictSearchInstance()->unidict->surface_cost(surface);
    if (!cost.has_value())
    {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(*cost));
    return 1;
}

/**
 * @brief Lua binding for UnidicSearch::lemma_costs() (spec 030 T045)
 *
 * Lua usage: local lemmas = UnidicSearch.lemmaCosts("読める")
 *            -- {{lemma = "読む", reading = "ヨム", cost = 6134}}, cheapest first
 *
 * An empty table when the surface is not in UniDic; nil when UniDic is
 * absent, so the caller can tell "UniDic splits this" from "no evidence".
 *
 * @param L Lua state with the surface string on the stack
 * @return 1 (array of {lemma, reading, cost}, or nil)
 */
static int32_t DictSearch_UNIDICT_lemma_costs(lua_State *L)
{
    RECORD_CALL();

    const char *surface = luaL_checkstring(L, -1);
    auto &unidict = getDictSearchInstance()->unidict;
    if (!unidict || !unidict->available())
    {
        lua_pushnil(L);
        return 1;
    }
    const auto lemmas = unidict->lemma_costs(surface);
    lua_createtable(L, static_cast<int32_t>(lemmas.size()), 0);
    lua_Integer index = 1;
    for (const auto &lemma : lemmas)
    {
        lua_createtable(L, 0, 3);
        lua_pushstring(L, lemma.lemma.c_str());
        lua_setfield(L, -2, "lemma");
        lua_pushstring(L, lemma.lemma_reading.c_str());
        lua_setfield(L, -2, "reading");
        lua_pushinteger(L, static_cast<lua_Integer>(lemma.cost));
        lua_setfield(L, -2, "cost");
        lua_rawseti(L, -2, index++);
    }
    return 1;
}

/**
 * @brief Lua binding for UnidicSearch::lemma_by_id()
 *
 * Lua usage: local lemma = Kaiwa.Unidict_lemma_by_id(12345)
 *
 * @param L Lua state with integer ID on stack
 * @return Number of return values pushed to Lua stack (1 = string)
 */
static int32_t DictSearch_UNIDICT_lemma_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Unidict lemma_by_id for ID {}\n", id);

    std::string result = getDictSearchInstance()->unidict->lemma_by_id(id);
    lua_pushstring(L, result.c_str());
    return 1;
}

/**
 * @brief Lua binding for UnidicSearch::lemma_reading_by_id()
 *
 * Lua usage: local reading = Kaiwa.Unidict_lemma_reading_by_id(12345)
 *
 * @param L Lua state with integer ID on stack
 * @return Number of return values pushed to Lua stack (1 = string)
 */
static int32_t DictSearch_UNIDICT_lemma_reading_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Unidict lemma_reading_by_id for ID {}\n", id);

    std::string result = getDictSearchInstance()->unidict->lemma_reading_by_id(id);
    lua_pushstring(L, result.c_str());
    return 1;
}

/**
 * @brief Lua binding for UnidicSearch::pos1_by_id()
 *
 * Lua usage: local pos = Kaiwa.Unidict_pos1_by_id(12345)
 *
 * @param L Lua state with integer ID on stack
 * @return Number of return values pushed to Lua stack (1 = string)
 */
static int32_t DictSearch_UNIDICT_pos1_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Unidict pos1_by_id for ID {}\n", id);

    std::string result = getDictSearchInstance()->unidict->pos1_by_id(id);
    lua_pushstring(L, result.c_str());
    return 1;
}

/**
 * @brief Lua binding for UnidicSearch::pos2_by_id()
 *
 * Lua usage: local pos2 = Kaiwa.Unidict_pos2_by_id(12345)
 *
 * @param L Lua state with integer ID on stack
 * @return Number of return values pushed to Lua stack (1 = string)
 */
static int32_t DictSearch_UNIDICT_pos2_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Unidict pos2_by_id for ID {}\n", id);

    std::string result = getDictSearchInstance()->unidict->pos2_by_id(id);
    lua_pushstring(L, result.c_str());
    return 1;
}

/**
 * @brief Lua binding for UnidicSearch::conjugation_type_by_id()
 *
 * Lua usage: local conj_type = Kaiwa.Unidict_conjugation_type_by_id(12345)
 *
 * @param L Lua state with integer ID on stack
 * @return Number of return values pushed to Lua stack (1 = string)
 */
static int32_t DictSearch_UNIDICT_conjugation_type_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Unidict conjugation_type_by_id for ID {}\n", id);

    std::string result = getDictSearchInstance()->unidict->conjugation_type_by_id(id);
    lua_pushstring(L, result.c_str());
    return 1;
}

/**
 * @brief Lua binding for UnidicSearch::conjugation_form_by_id()
 *
 * Lua usage: local conj_form = Kaiwa.Unidict_conjugation_form_by_id(12345)
 *
 * @param L Lua state with integer ID on stack
 * @return Number of return values pushed to Lua stack (1 = string)
 */
static int32_t DictSearch_UNIDICT_conjugation_form_by_id(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Unidict conjugation_form_by_id for ID {}\n", id);

    std::string result = getDictSearchInstance()->unidict->conjugation_form_by_id(id);
    lua_pushstring(L, result.c_str());
    return 1;
}

// ========================================================================
// Convenience Functions
// ========================================================================

/**
 * @brief Lua binding for UnidicSearch::get_entry()
 *
 * Returns a Lua table with all entry fields.
 *
 * Lua usage:
 *   local entry = Kaiwa.Unidict_get_entry(12345)
 *   if entry.found then
 *     print(entry.pos1)  -- "動詞"
 *     print(entry.lemma) -- "行く"
 *   end
 *
 * @param L Lua state with integer ID on stack
 * @return Number of return values pushed to Lua stack (1 = table)
 */
static int32_t DictSearch_UNIDICT_get_entry(lua_State *L)
{
    RECORD_CALL();

    auto id = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Unidict get_entry for ID {}\n", id);

    auto entry = getDictSearchInstance()->unidict->get_entry(id);

    // Create Lua table
    lua_newtable(L);

    // Add found flag
    lua_pushboolean(L, entry.found);
    lua_setfield(L, -2, "found");

    if (entry.found)
    {
        // Add ID
        lua_pushinteger(L, entry.id);
        lua_setfield(L, -2, "id");

        // Add surface
        lua_pushstring(L, entry.surface.c_str());
        lua_setfield(L, -2, "surface");

        // Add lemma
        lua_pushstring(L, entry.lemma.c_str());
        lua_setfield(L, -2, "lemma");

        // Add reading
        lua_pushstring(L, entry.lemma_reading.c_str());
        lua_setfield(L, -2, "reading");

        // Add POS1
        lua_pushstring(L, entry.pos1.c_str());
        lua_setfield(L, -2, "pos1");

        // Add POS2
        lua_pushstring(L, entry.pos2.c_str());
        lua_setfield(L, -2, "pos2");

        // Add POS3
        lua_pushstring(L, entry.pos3.c_str());
        lua_setfield(L, -2, "pos3");

        // Add POS4
        lua_pushstring(L, entry.pos4.c_str());
        lua_setfield(L, -2, "pos4");

        // Add conjugation_type
        lua_pushstring(L, entry.conjugation_type.c_str());
        lua_setfield(L, -2, "conjugation_type");

        // Add conjugation_form
        lua_pushstring(L, entry.conjugation_form.c_str());
        lua_setfield(L, -2, "conjugation_form");
    }

    return 1; // Return the table
}

/**
 * @brief Lua binding for UnidicSearch::lookup_first()
 *
 * Returns a Lua table with the first matching entry, or a table with found=false.
 * This is the most convenient method for simple word lookups.
 *
 * Lua usage:
 *   local entry = Kaiwa.Unidict_lookup_first("行く")
 *   if entry.found then
 *     print(entry.pos1)  -- "動詞"
 *     print(entry.lemma) -- "行く"
 *   else
 *     print("Word not found")
 *   end
 *
 * @param L Lua state with string word on stack
 * @return Number of return values pushed to Lua stack (1 = table)
 */
static int32_t DictSearch_UNIDICT_lookup_first(lua_State *L)
{
    RECORD_CALL();

    if (!lua_isstring(L, -1))
    {
        LOG_INFO("[Lua Error]: Expected string argument. {}::{}()\n", __FILE__, __FUNCTION__);

        // Return empty table with found=false
        lua_newtable(L);
        lua_pushboolean(L, 0);
        lua_setfield(L, -2, "found");
        return 1;
    }

    const char *word = lua_tostring(L, -1);
    LOG_DEBUG("[LUA] Unidict lookup_first for '{}'\n", word);

    auto entry = getDictSearchInstance()->unidict->lookup_first(word);

    // Create Lua table (same structure as get_entry)
    lua_newtable(L);

    // Add found flag
    lua_pushboolean(L, entry.found);
    lua_setfield(L, -2, "found");

    if (entry.found)
    {
        // Add ID
        lua_pushinteger(L, entry.id);
        lua_setfield(L, -2, "id");

        // Add surface
        lua_pushstring(L, entry.surface.c_str());
        lua_setfield(L, -2, "surface");

        // Add lemma
        lua_pushstring(L, entry.lemma.c_str());
        lua_setfield(L, -2, "lemma");

        // Add reading
        lua_pushstring(L, entry.lemma_reading.c_str());
        lua_setfield(L, -2, "reading");

        // Add POS1
        lua_pushstring(L, entry.pos1.c_str());
        lua_setfield(L, -2, "pos1");

        // Add POS2
        lua_pushstring(L, entry.pos2.c_str());
        lua_setfield(L, -2, "pos2");

        // Add POS3
        lua_pushstring(L, entry.pos3.c_str());
        lua_setfield(L, -2, "pos3");

        // Add POS4
        lua_pushstring(L, entry.pos4.c_str());
        lua_setfield(L, -2, "pos4");

        // Add conjugation_type
        lua_pushstring(L, entry.conjugation_type.c_str());
        lua_setfield(L, -2, "conjugation_type");

        // Add conjugation_form
        lua_pushstring(L, entry.conjugation_form.c_str());
        lua_setfield(L, -2, "conjugation_form");

        LOG_DEBUG("[LUA] Unidict lookup_first - Found: POS1='{}', lemma='{}'\n", entry.pos1, entry.lemma);
    }
    else
    {
        LOG_DEBUG("[LUA] Unidict lookup_first - Word '{}' not found\n", word);
    }

    return 1; // Return the table
}

// ========================================================================
// Registration Function
// ========================================================================

/**
 * @brief Register all Unidict Lua functions
 *
 * Creates a global Lua table "UnidicSearch" with all binding functions.
 * Called during Lua initialization.
 */
static const luaL_Reg UnidicSearchMethodsLib[] = {{"lookup", DictSearch_UNIDICT_lookup},
                                                  {"IDbySurface", DictSearch_UNIDICT_id_by_surface},
                                                  {"IDbyLemma", DictSearch_UNIDICT_id_by_lemma},
                                                  {"surfaceByID", DictSearch_UNIDICT_surface_by_id},
                                                  {"lemmaByID", DictSearch_UNIDICT_lemma_by_id},
                                                  {"lemmaReadingByID", DictSearch_UNIDICT_lemma_reading_by_id},
                                                  {"pos1ByID", DictSearch_UNIDICT_pos1_by_id},
                                                  {"pos2ByID", DictSearch_UNIDICT_pos2_by_id},
                                                  {"conjugationTypeByID", DictSearch_UNIDICT_conjugation_type_by_id},
                                                  {"conjugationFormByID", DictSearch_UNIDICT_conjugation_form_by_id},
                                                  {"getEntry", DictSearch_UNIDICT_get_entry},
                                                  {"lookupFirst", DictSearch_UNIDICT_lookup_first},
                                                  {"surfaceCost", DictSearch_UNIDICT_surface_cost},
                                                  {"lemmaCosts", DictSearch_UNIDICT_lemma_costs},
                                                  {nullptr, nullptr}};

void registerUnidicSearch(lua_State *L)
{
    RECORD_CALL();
    LOG_DEBUG("[LUA] Registering UnidicSearch module\n");

    luaL_newlib(L, UnidicSearchMethodsLib);
    lua_setglobal(L, "UnidicSearch");
    // Note: lua_setglobal already pops the table
}

} // namespace LuaScripting
