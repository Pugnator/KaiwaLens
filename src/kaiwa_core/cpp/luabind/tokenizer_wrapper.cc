/**
 * @file tokenizer_wrapper.cc
 * @brief Lua bindings for the Maximum Matching tokenizer.
 *
 * Exposes a global `Tokenizer` table with:
 *   - `Tokenizer.tokenize(text)` → array of { text, start, end, known, dict_id }
 *   - `Tokenizer.words(text)`    → array of word strings
 */

#include "dict_search.hpp"
#include "dicts/dict_mgmt.hpp"
#include "nihongo/tokenizer.hpp"
#include "nihongo/tokenizer_dicts.hpp"
#include "nihongo/grammar/unidic_lemmatizer_source.hpp"
#include <luabind/lua_bind.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
  static std::shared_ptr<Search::DictSearch> &getDictSearchInstance()
  {
    static auto inst = std::make_shared<Search::DictSearch>(); // NOSONAR — lazy init requires function-local static
    return inst;
  }

  static int Tokenizer_tokenize(lua_State *L)
  {
    RECORD_CALL();

    const char *input = luaL_checkstring(L, 1);
    auto &ds = getDictSearchInstance();
    Tokenizer::JMDictTokenizerDict dict(ds->jmdict.get());
    Tokenizer::Options opts;
    opts.morph_recheck = !DictManagement::isUniDicEmpty();
    // Corpus-verified (tst_tokenizer_corpus.cc): frequency weighting improves
    // segmentation on top of morph_recheck; bidirectional measurably hurts.
    opts.frequency_weighted = true;
    Grammar::UniDicLemmatizerSource morphSrc(ds->unidict.get());
    Tokenizer::MaxMatchTokenizer tk(dict, opts, opts.morph_recheck ? &morphSrc : nullptr);
    const std::vector<Tokenizer::Token> tokens = tk.tokenize(input);

    lua_createtable(L, static_cast<int>(tokens.size()), 0);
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

      lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
  }

  static int Tokenizer_words(lua_State *L)
  {
    RECORD_CALL();

    const char *input = luaL_checkstring(L, 1);
    auto &ds = getDictSearchInstance();
    Tokenizer::JMDictTokenizerDict dict(ds->jmdict.get());
    Tokenizer::MaxMatchTokenizer tk(dict);
    return luaPushVectorString(L, tk.words(input));
  }

  static const luaL_Reg TokenizerMethodsLib[] = {
      {"tokenize", Tokenizer_tokenize},
      {"words", Tokenizer_words},
      {nullptr, nullptr}};

  void registerTokenizer(lua_State *L)
  {
    luaL_newlib(L, TokenizerMethodsLib);
    lua_setglobal(L, "Tokenizer");
    // Note: lua_setglobal already pops the table
  }
}
