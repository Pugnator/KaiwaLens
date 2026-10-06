#include "dict_search.hh"
#include "nihongo/jmdict_search.hh"
#include "nihongo/search/impl/jmdict_surfaces.hh"
#include <cstdint>
#include <luabind/lua_bind.hh>
#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <span>
#include <string_view>

namespace LuaScripting
{
static std::shared_ptr<Search::DictSearch> &getDictSearchInstance()
{
    // Issue #269: one process-wide corpus connection for every binding.
    return Search::DictSearch::sharedInstance();
}

static int32_t DictSearch_JMDICT_search(lua_State *L)
{
    RECORD_CALL();

    if (!lua_istable(L, -1))
    {
        LOG_INFO("[Lua Error]: Expected a table as argument. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }

    // Retrieve the 'word' field from the Lua table
    lua_getfield(L, -1, "stringToSearch");
    if (!lua_isstring(L, -1))
    {
        LOG_INFO("[Lua Error]: 'word' field is not a string. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }
    const char *word = lua_tostring(L, -1);
    lua_pop(L, 1); // Pop the 'word' field value from the stack

    // Retrieve the 'language' field from the Lua table
    lua_getfield(L, -1, "language");
    if (!lua_isstring(L, -1))
    {
        LOG_INFO("[Lua Error]: 'language' field is not a string. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }
    const char *language = lua_tostring(L, -1);
    lua_pop(L, 1); // Pop the 'language' field value from the stack

    // Retrieve the 'searchInKanji' field from the Lua table
    lua_getfield(L, -1, "searchInKanji");
    if (!lua_isboolean(L, -1))
    {
        LOG_INFO("[Lua Error]: 'searchInKanji' field is not a boolean. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }
    bool searchInKanji = lua_toboolean(L, -1);
    lua_pop(L, 1); // Pop the 'searchInKanji' field value from the stack

    // Retrieve the 'searchInKana' field from the Lua table
    lua_getfield(L, -1, "searchInKana");
    if (!lua_isboolean(L, -1))
    {
        LOG_INFO("[Lua Error]: 'searchInKana' field is not a boolean. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }
    lua_toboolean(L, -1);
    lua_pop(L, 1); // Pop the 'searchInKana' field value from the stack

    // Retrieve the 'searchInReading' field from the Lua table
    lua_getfield(L, -1, "searchInReading");
    if (!lua_isboolean(L, -1))
    {
        LOG_INFO("[Lua Error]: 'searchInReading' field is not a boolean. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }
    bool searchInReading = lua_toboolean(L, -1);
    lua_pop(L, 1); // Pop the 'searchInReading' field value from the stack

    // Retrieve the 'searchInGlossary' field from the Lua table
    lua_getfield(L, -1, "searchInGlossary");
    if (!lua_isboolean(L, -1))
    {
        LOG_INFO("[Lua Error]: 'searchInGlossary' field is not a boolean. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }
    bool searchInGlossary = lua_toboolean(L, -1);
    lua_pop(L, 1); // Pop the 'searchInGlossary' field value from the stack

    // Retrieve the 'searchInExamples' field from the Lua table
    lua_getfield(L, -1, "searchInExamples");
    if (!lua_isboolean(L, -1))
    {
        LOG_INFO("[Lua Error]: 'searchInExamples' field is not a boolean. {}::{}()\n", __FILE__, __FUNCTION__);
        return 0;
    }
    bool searchInExamples = lua_toboolean(L, -1);
    lua_pop(L, 1); // Pop the 'searchInExamples' field value from the stack

    std::string searchForWord(word);
    LOG_DEBUG("[LUA] Search for entries for the input '{}'\n", searchForWord);

    auto request = std::make_unique<Search::SearchRequest>(searchForWord);
    request->setLanguage(language);
    request->enableSearchInWriting(searchInKanji);
    request->enableSearchInReading(searchInReading);
    request->enableSearchInGlossary(searchInGlossary);
    request->enableSearchInExamples(searchInExamples);

    auto result = getDictSearchInstance()->jmdict->search(std::move(request));

    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_JMDICT_cross_refs_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Cross-reference by ID {}\n", index);

    auto result = getDictSearchInstance()->jmdict->cross_refs_by_id(index);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_JMDICT_gloss_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Gloss by ID {}\n", index);

    auto result = getDictSearchInstance()->jmdict->gloss_by_id(index);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_reading_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Reading by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->reading_by_id(index);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_misc_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Gloss by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->relevantInfo_by_id(index);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_sense_info_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Sense by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->sense_info_by_id(index);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_kanji_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Writing by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->kanji_by_id(index);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_pos_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] POS by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->pos_by_id(index);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_all_possible_misc_values(lua_State *L)
{
    RECORD_CALL();
    std::vector<std::string> result = getDictSearchInstance()->jmdict->all_possible_relevantInfo_values();
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_all_possible_dialect_values(lua_State *L)
{
    RECORD_CALL();
    std::vector<std::string> result = getDictSearchInstance()->jmdict->all_possible_dialect_values();
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_all_possible_field_values(lua_State *L)
{
    RECORD_CALL();
    std::vector<std::string> result = getDictSearchInstance()->jmdict->all_possible_fieldOfApplication_values();
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_JMDICT_all_possible_pos_values(lua_State *L)
{
    RECORD_CALL();
    auto result = getDictSearchInstance()->jmdict->all_possible_pos_values();
    return luaPushVectorString(L, result);
}

/// Ids as a Lua array.
static void pushIds(lua_State *L, std::span<const uint32_t> ids)
{
    lua_createtable(L, static_cast<int32_t>(ids.size()), 0);
    for (std::size_t i = 0; i < ids.size(); ++i)
    {
        lua_pushinteger(L, static_cast<lua_Integer>(ids[i]));
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
}

// IDbyKanji and IDbyReading answer from the corpus's map of every keb and
// reb (spec 038): the ids id_by_kanji and id_by_reading give, in their
// order, with no query and no log line; the scan asks a few hundred a
// line. A corpus without the map (one being built, or a test's own) is
// asked as before.
static int32_t DictSearch_JMDICT_id_by_kanji(lua_State *L)
{
    RECORD_CALL();
    std::size_t length = 0;
    const char *word = luaL_checklstring(L, -1, &length);
    auto &jmdict = getDictSearchInstance()->jmdict;
    if (const auto map = jmdict->surfaceMap())
    {
        const auto at = map->find(std::string_view(word, length));
        pushIds(L, at ? map->kanjiEntries(*at) : std::span<const uint32_t>());
        return 1;
    }
    return luaPushVectorInt(L, jmdict->id_by_kanji(std::string(word, length)));
}

static int32_t DictSearch_id_by_reading(lua_State *L)
{
    RECORD_CALL();
    std::size_t length = 0;
    const char *word = luaL_checklstring(L, -1, &length);
    auto &jmdict = getDictSearchInstance()->jmdict;
    if (const auto map = jmdict->surfaceMap())
    {
        const auto at = map->find(std::string_view(word, length));
        pushIds(L, at ? map->readingEntries(*at) : std::span<const uint32_t>());
        return 1;
    }
    return luaPushVectorInt(L, jmdict->id_by_reading(std::string(word, length)));
}

// A spelling's ids as a keb and as a reb, two arrays, in one crossing where
// the scan made two (spec 038). Which one counts first is the stemmer's.
static int32_t DictSearch_JMDICT_ids_of_spelling(lua_State *L)
{
    RECORD_CALL();
    std::size_t length = 0;
    const char *word = luaL_checklstring(L, 1, &length);
    auto &jmdict = getDictSearchInstance()->jmdict;
    if (const auto map = jmdict->surfaceMap())
    {
        const auto at = map->find(std::string_view(word, length));
        pushIds(L, at ? map->kanjiEntries(*at) : std::span<const uint32_t>());
        pushIds(L, at ? map->readingEntries(*at) : std::span<const uint32_t>());
        return 2;
    }
    const std::string spelling(word, length);
    luaPushVectorInt(L, jmdict->id_by_kanji(spelling));
    luaPushVectorInt(L, jmdict->id_by_reading(spelling));
    return 2;
}

// Every prefix of the text, up to the given number of codepoints, that is a
// keb or a reb: {[length] = {kanji = ids, reading = ids}}. The scan asks it
// once a position, where it asked two lookups a prefix (spec 038); empty
// without the map.
static int32_t DictSearch_JMDICT_ids_of_prefixes(lua_State *L)
{
    RECORD_CALL();
    std::size_t length = 0;
    const char *text = luaL_checklstring(L, 1, &length);
    const auto most = luaCheckInteger<uint32_t>(L, 2);
    lua_newtable(L);
    const auto map = getDictSearchInstance()->jmdict->surfaceMap();
    if (!map)
    {
        return 1;
    }
    for (const auto &[codepoints, index] : map->prefixes(std::string_view(text, length), most))
    {
        lua_createtable(L, 0, 2);
        pushIds(L, map->kanjiEntries(index));
        lua_setfield(L, -2, "kanji");
        pushIds(L, map->readingEntries(index));
        lua_setfield(L, -2, "reading");
        lua_rawseti(L, -2, static_cast<lua_Integer>(codepoints));
    }
    return 1;
}

// Binding for id_by_glossary method
static int32_t DictSearch_id_by_gloss(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    auto result = getDictSearchInstance()->jmdict->id_by_glossary(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_field method
static int32_t DictSearch_id_by_field(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    std::vector<uint32_t> result = getDictSearchInstance()->jmdict->id_by_fieldOfApplication(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_pos method
static int32_t DictSearch_id_by_pos(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    std::vector<uint32_t> result = getDictSearchInstance()->jmdict->id_by_pos(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_misc method
static int32_t DictSearch_id_by_misc(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    std::vector<uint32_t> result = getDictSearchInstance()->jmdict->id_by_relevantInfo(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_dialect method
static int32_t DictSearch_id_by_dialect(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    std::vector<uint32_t> result = getDictSearchInstance()->jmdict->id_by_dialect(searchForWord);
    return luaPushVectorInt(L, result);
}

static const luaL_Reg DictSearchMethodsLib[] = {
    {"kanjiByID", DictSearch_JMDICT_kanji_by_id},
    {"search", DictSearch_JMDICT_search},
    {"crossRefsByID", DictSearch_JMDICT_cross_refs_by_id},
    {"glossByID", DictSearch_JMDICT_gloss_by_id},
    {"readingByID", DictSearch_JMDICT_reading_by_id},
    {"miscByID", DictSearch_JMDICT_misc_by_id},
    {"senseInfoByID", DictSearch_JMDICT_sense_info_by_id},
    {"posByID", DictSearch_JMDICT_pos_by_id},
    {"allPossibleMiscValues", DictSearch_JMDICT_all_possible_misc_values},
    {"allPossibleDialectValues", DictSearch_JMDICT_all_possible_dialect_values},
    {"allPossibleFieldValues", DictSearch_JMDICT_all_possible_field_values},
    {"allPossiblePOSValues", DictSearch_JMDICT_all_possible_pos_values},
    {"IDbyKanji", DictSearch_JMDICT_id_by_kanji},
    {"IDbyReading", DictSearch_id_by_reading},
    {"idsOfSpelling", DictSearch_JMDICT_ids_of_spelling},
    {"idsOfPrefixes", DictSearch_JMDICT_ids_of_prefixes},
    {"IDbyGloss", DictSearch_id_by_gloss},
    {"IDbyField", DictSearch_id_by_field},
    {"IDbyPOS", DictSearch_id_by_pos},
    {"IDbyMisc", DictSearch_id_by_misc},
    {"IDbyDialect", DictSearch_id_by_dialect},
    {nullptr, nullptr}};

void registerDictSearch(lua_State *L)
{
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "JmdictSearch");
    // Note: lua_setglobal already pops the table
    // KanjiDict
    registerKanjiSearch(L);
    // JLPT
    registerJlptSearch(L);
    // Examples
    registerExamplesSearch(L);
    // KanjiVG
    registerKanjiVgSearch(L);
    // Synonyms
    registerSynonymsSearch(L);
    // Unidict
    registerUnidicSearch(L);
    // Tokenizer
    registerTokenizer(L);
    // Morph lemmatizer
    registerMorph(L);
}
} // namespace LuaScripting
