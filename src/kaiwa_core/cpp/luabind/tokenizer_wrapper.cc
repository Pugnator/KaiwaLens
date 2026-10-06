/**
 * @file tokenizer_wrapper.cc
 * @brief Lua bindings for the tokenizer engine.
 *
 * The engine as Segmenter::engine configures it, for comparing engines; a
 * line's words, as every surface shows them, are `Stemmer.segment`.
 *
 * Exposes a global `Tokenizer` table with:
 *   - `Tokenizer.tokenize(text)` → array of { text, start, end, known, dict_id }
 *   - `Tokenizer.words(text)`    → array of word strings
 */

#include "dict_search.hh"
#include "nihongo/segmenter.hh"
#include "nihongo/tokenizer_dicts.hh"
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

static int32_t Tokenizer_tokenize(lua_State *L)
{
    RECORD_CALL();

    const char *input = luaL_checkstring(L, 1);
    auto &ds = getDictSearchInstance();
    Tokenizer::JMDictTokenizerDict dict(ds->jmdict.get());
    const auto tk = Segmenter::engine(dict, *ds);
    const std::vector<Tokenizer::Token> tokens = tk->tokenize(input);

    lua_createtable(L, static_cast<int32_t>(tokens.size()), 0);
    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        const Tokenizer::Token &t = tokens[i];
        lua_createtable(L, 0, 5);

        lua_pushstring(L, t.text.c_str());
        lua_setfield(L, -2, "text");
        lua_pushinteger(L, static_cast<lua_Integer>(t.start));
        lua_setfield(L, -2, "start");
        lua_pushinteger(L, static_cast<lua_Integer>(t.end));
        lua_setfield(L, -2, "end");
        lua_pushboolean(L, t.known ? 1 : 0);
        lua_setfield(L, -2, "known");
        if (t.dict_id.has_value())
        {
            lua_pushinteger(L, static_cast<lua_Integer>(*t.dict_id));
        }
        else
        {
            lua_pushnil(L);
        }
        lua_setfield(L, -2, "dict_id");

        lua_rawseti(L, -2, static_cast<int32_t>(i + 1));
    }
    return 1;
}

static int32_t Tokenizer_words(lua_State *L)
{
    RECORD_CALL();

    const char *input = luaL_checkstring(L, 1);
    auto &ds = getDictSearchInstance();
    Tokenizer::JMDictTokenizerDict dict(ds->jmdict.get());
    // The same engine as Tokenizer.tokenize, or the two disagree about where
    // the boundaries are for the same input (#265).
    const auto tk = Segmenter::engine(dict, *ds);

    return luaPushVectorString(L, tk->words(input));
}

static const luaL_Reg TokenizerMethodsLib[] = {
    {"tokenize", Tokenizer_tokenize}, {"words", Tokenizer_words}, {nullptr, nullptr}};

void registerTokenizer(lua_State *L)
{
    luaL_newlib(L, TokenizerMethodsLib);
    lua_setglobal(L, "Tokenizer");
    // Note: lua_setglobal already pops the table
}
} // namespace LuaScripting
