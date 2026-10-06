#include <cstdint>
#include <lua.hpp>
#include "dict_search.hh"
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

static int32_t DictSearch_by_inflected_form(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->examples_for_inflected_form(text);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_by_inflected_form_with_audio(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->voiced_examples_for_inflected_form(text);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_by_plain_form(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->examples_for_plain_form(text);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_by_reading(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->examples_for_reading(text);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_by_tatoeba_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->example->tatoeba_example(id);
    return luaPushString(L, result);
}

static int32_t DictSearch_eng_translation_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->example->tatoeba_translation_eng(id);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_rus_translation_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->example->tatoeba_translation_rus(id);
    return luaPushVectorString(L, result);
}

static int32_t DictSearch_by_plain_form_with_audio(lua_State *L)
{
    RECORD_CALL();
    auto text = luaL_checkstring(L, -1);
    std::vector<uint32_t> result = getDictSearchInstance()->example->voiced_examples_for_plain_form(text);
    return luaPushVectorInt(L, result);
}

static int32_t DictSearch_audio_by_tatoeba_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    uint32_t result = getDictSearchInstance()->example->audio_for_example(id);
    lua_pushinteger(L, result);
    return 1;
}

static int32_t DictSearch_audio_link_by_id(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    auto result = getDictSearchInstance()->example->url_for_audio_example(id);
    return luaPushString(L, result);
}

static int32_t DictSearch_by_english_text(lua_State *L)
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

/// TatoebaSearch.wordsOfSentence(id) -> { {plain_form, reading}, ... } (spec 032 T058).
static int32_t DictSearch_words_of_sentence(lua_State *L)
{
    RECORD_CALL();
    auto id = luaCheckInteger<uint32_t>(L, -1);
    const auto words = getDictSearchInstance()->example->words_of_sentence(id);
    lua_createtable(L, static_cast<int32_t>(words.size()), 0);
    for (std::size_t i = 0; i < words.size(); ++i)
    {
        lua_createtable(L, 0, 2);
        lua_pushlstring(L, words[i].first.data(), words[i].first.size());
        lua_setfield(L, -2, "plain_form");
        lua_pushlstring(L, words[i].second.data(), words[i].second.size());
        lua_setfield(L, -2, "reading");
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

/// TatoebaSearch.examplesContaining(text, limit = 20) -> translated sentence
/// ids whose text contains @p text: the kanji filter (spec 012 E003).
static int32_t DictSearch_examples_containing(lua_State *L)
{
    RECORD_CALL();
    const std::string text = luaL_checkstring(L, 1);
    const auto limit = static_cast<std::size_t>(luaL_optinteger(L, 2, 20));
    return luaPushVectorInt(L, getDictSearchInstance()->example->examples_containing(text, limit));
}

/// TatoebaSearch.sentenceIds() -> every sentence with words, in id order.
static int32_t DictSearch_sentence_ids(lua_State *L)
{
    RECORD_CALL();
    return luaPushVectorInt(L, getDictSearchInstance()->example->sentence_ids());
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
                                                {"wordsOfSentence", DictSearch_words_of_sentence},
                                                {"sentenceIds", DictSearch_sentence_ids},
                                                {"examplesContaining", DictSearch_examples_containing},
                                                {nullptr, nullptr}};

void registerExamplesSearch(lua_State *L)
{
    luaL_newlib(L, DictSearchMethodsLib);
    lua_setglobal(L, "TatoebaSearch");
}
} // namespace LuaScripting