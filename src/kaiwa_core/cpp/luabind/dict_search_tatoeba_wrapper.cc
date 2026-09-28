#include <lua.hpp>
#include "dict_search.hpp"
#include <luabind/lua_bind.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
static std::shared_ptr<Search::DictSearch> &getDictSearchInstance()
{
    // Issue #269: one process-wide corpus connection for every binding.
    return Search::DictSearch::sharedInstance();
}

static int DictSearch_by_inflected_form(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->examples_for_inflected_form(text);
    return luaPushVectorInt(L, result);
}

static int DictSearch_by_inflected_form_with_audio(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->voiced_examples_for_inflected_form(text);
    return luaPushVectorInt(L, result);
}

static int DictSearch_by_plain_form(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->examples_for_plain_form(text);
    return luaPushVectorInt(L, result);
}

static int DictSearch_by_reading(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->examples_for_reading(text);
    return luaPushVectorInt(L, result);
}

static int DictSearch_by_tatoeba_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->example->tatoeba_example(id);
    return luaPushString(L, result);
}

static int DictSearch_eng_translation_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->example->tatoeba_translation_eng(id);
    return luaPushVectorString(L, result);
}

static int DictSearch_rus_translation_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->example->tatoeba_translation_rus(id);
    return luaPushVectorString(L, result);
}

static int DictSearch_by_plain_form_with_audio(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->voiced_examples_for_plain_form(text);
    return luaPushVectorInt(L, result);
}

static int DictSearch_audio_by_tatoeba_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    uint32_t result = getDictSearchInstance()->example->audio_for_example(id);
    lua_pushinteger(L, result);
    return 1;
}

static int DictSearch_audio_link_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->example->url_for_audio_example(id);
    return luaPushString(L, result);
}

static int DictSearch_by_english_text(lua_State *L)
{
    RECORD_CALL();

    // Get English text parameter (required)
    auto english_text = luaL_checkstring(L, 1);

    // Get optional limit parameter (defaults to 0 = no limit)
    size_t limit = 0;
    if (lua_gettop(L) >= 2 && lua_isnumber(L, 2))
    {
        limit = static_cast<size_t>(luaL_checkinteger(L, 2));
    }

    std::vector<uint32_t> result = getDictSearchInstance()->example->examples_by_english_text(english_text, limit);
    return luaPushVectorInt(L, result);
}

static const luaL_Reg DictSearchMethodsLib[] = {{"exampleForUsage", DictSearch_by_inflected_form},
                                                {"audioExampleForUsage", DictSearch_by_inflected_form_with_audio},
                                                {"exampleForWriting", DictSearch_by_plain_form},
                                                {"audioExampleForWriting", DictSearch_by_plain_form_with_audio},
                                                {"exampleForReading", DictSearch_by_reading},
                                                {"exampleById", DictSearch_by_tatoeba_id},
                                                {"exampleByEnglishText", DictSearch_by_english_text},
                                                {"engTranslationByID", DictSearch_eng_translation_by_id},
                                                {"rusTranslationByID", DictSearch_rus_translation_by_id},
                                                {"audioByTatoebaID", DictSearch_audio_by_tatoeba_id},
                                                {"audioLinkbyID", DictSearch_audio_link_by_id},
                                                {nullptr, nullptr}};

void registerExamplesSearch(lua_State *L)
{
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "TatoebaSearch");
}
} // namespace LuaScripting