#include "dict_search.hh"
#include "nihongo/jmdict_search.hh"
#include "nihongo/tokenizer_dicts.hh"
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

static int DictSearch_JMDICT_search(lua_State *L)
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

static int DictSearch_JMDICT_cross_refs_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Cross-reference by ID {}\n", index);

    auto result = getDictSearchInstance()->jmdict->cross_refs_by_id(index);
    return luaPushVectorInt(L, result);
}

static int DictSearch_JMDICT_gloss_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Gloss by ID {}\n", index);

    auto result = getDictSearchInstance()->jmdict->gloss_by_id(index);
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_reading_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Reading by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->reading_by_id(index);
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_misc_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Gloss by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->relevantInfo_by_id(index);
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_sense_info_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Sense by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->sense_info_by_id(index);
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_kanji_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] Writing by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->kanji_by_id(index);
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_pos_by_id(lua_State *L)
{
    RECORD_CALL();

    auto index = luaCheckInteger<uint32_t>(L, -1);
    LOG_DEBUG("[LUA] POS by ID {}\n", index);

    std::vector<std::string> result = getDictSearchInstance()->jmdict->pos_by_id(index);
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_all_possible_misc_values(lua_State *L)
{
    RECORD_CALL();
    std::vector<std::string> result = getDictSearchInstance()->jmdict->all_possible_relevantInfo_values();
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_all_possible_dialect_values(lua_State *L)
{
    RECORD_CALL();
    std::vector<std::string> result = getDictSearchInstance()->jmdict->all_possible_dialect_values();
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_all_possible_field_values(lua_State *L)
{
    RECORD_CALL();
    std::vector<std::string> result = getDictSearchInstance()->jmdict->all_possible_fieldOfApplication_values();
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_all_possible_pos_values(lua_State *L)
{
    RECORD_CALL();
    auto result = getDictSearchInstance()->jmdict->all_possible_pos_values();
    return luaPushVectorString(L, result);
}

static int DictSearch_JMDICT_id_by_kanji(lua_State *L)
{
    RECORD_CALL();

    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);
    LOG_DEBUG("[LUA] Possible IDs for the word {}\n", searchForWord);

    auto &jmdict = getDictSearchInstance()->jmdict;
    // A spelling that is no keb and no reb has no id: answered from memory.
    // The scan asks this of every prefix of a line (Stemmer.segment), and
    // nearly all of them are no word.
    if (Tokenizer::indexedSurface(jmdict.get(), searchForWord) == false)
    {
        return luaPushVectorInt(L, std::vector<uint32_t>{});
    }
    auto result = jmdict->id_by_kanji(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_reading method
static int DictSearch_id_by_reading(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    auto &jmdict = getDictSearchInstance()->jmdict;
    // As IDbyKanji: no keb and no reb, no id.
    if (Tokenizer::indexedSurface(jmdict.get(), searchForWord) == false)
    {
        return luaPushVectorInt(L, std::vector<uint32_t>{});
    }
    auto result = jmdict->id_by_reading(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_glossary method
static int DictSearch_id_by_gloss(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    auto result = getDictSearchInstance()->jmdict->id_by_glossary(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_field method
static int DictSearch_id_by_field(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    std::vector<uint32_t> result = getDictSearchInstance()->jmdict->id_by_fieldOfApplication(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_pos method
static int DictSearch_id_by_pos(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    std::vector<uint32_t> result = getDictSearchInstance()->jmdict->id_by_pos(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_misc method
static int DictSearch_id_by_misc(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, -1);
    std::string searchForWord(word);

    std::vector<uint32_t> result = getDictSearchInstance()->jmdict->id_by_relevantInfo(searchForWord);
    return luaPushVectorInt(L, result);
}

// Binding for id_by_dialect method
static int DictSearch_id_by_dialect(lua_State *L)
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
