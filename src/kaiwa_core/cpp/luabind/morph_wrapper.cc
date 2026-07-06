/**
 * @file morph_wrapper.cc
 * @brief Lua bindings for Grammar::Lemmatizer.
 *
 * Exposes a global `Morph` table with:
 *   - `Morph.lemma(word)`    → string (dictionary form, or word itself if OOV)
 *   - `Morph.analyze(text)`  → array of { surface, lemma, reading, pos,
 *                               conj_type, conj_form, found, via_fallback }
 */

#include "dict_search.hpp"
#include "nihongo/grammar/lemmatizer.hpp"
#include "nihongo/grammar/unidic_lemmatizer_source.hpp"
#include "nihongo/grammar/stemmer.hpp"
#include <luabind/lua_bind.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace LuaScripting
{
  namespace
  {
    static std::shared_ptr<Search::DictSearch> &getMorphDictSearch()
    {
      static auto inst = std::make_shared<Search::DictSearch>(); // NOSONAR — lazy singleton
      return inst;
    }

    static Grammar::UniDicLemmatizerSource &getUniDicSource()
    {
      static Grammar::UniDicLemmatizerSource src(getMorphDictSearch()->unidict.get()); // NOSONAR
      return src;
    }

    static Grammar::Lemmatizer &getLemmatizer()
    {
      static Grammar::Lemmatizer lem(                                     // NOSONAR
          getUniDicSource(),
          [](std::string_view s) -> std::string
          {
            if (s.empty()) return {};
            const auto cp32 = UnicodeConvert::detail::utf8ToUtf32(s);
            if (cp32.empty()) return {};
            const char32_t last = cp32.back();
            if (last < U'\u3040' || last > U'\u309f') return {};
            Grammar::Stemmer st{std::string(s)};
            return st.getStemmed();
          });
      return lem;
    }

    static void pushLemmaResult(lua_State *L, const Grammar::LemmaResult &r)
    {
      lua_createtable(L, 0, 8);

      lua_pushstring(L, r.surface.c_str());
      lua_setfield(L, -2, "surface");
      lua_pushstring(L, r.lemma.c_str());
      lua_setfield(L, -2, "lemma");
      lua_pushstring(L, r.reading.c_str());
      lua_setfield(L, -2, "reading");
      lua_pushstring(L, r.pos.c_str());
      lua_setfield(L, -2, "pos");
      lua_pushstring(L, r.conjugation_type.c_str());
      lua_setfield(L, -2, "conj_type");
      lua_pushstring(L, r.conjugation_form.c_str());
      lua_setfield(L, -2, "conj_form");
      lua_pushboolean(L, r.found ? 1 : 0);
      lua_setfield(L, -2, "found");
      lua_pushboolean(L, r.via_fallback ? 1 : 0);
      lua_setfield(L, -2, "via_fallback");
    }
  }

  static int Morph_lemma(lua_State *L)
  {
    RECORD_CALL();
    const char *word = luaL_checkstring(L, 1);
    const Grammar::LemmaResult r = getLemmatizer().lemmatize(word);
    lua_pushstring(L, r.lemma.c_str());
    return 1;
  }

  static int Morph_analyze(lua_State *L)
  {
    RECORD_CALL();
    const char *text = luaL_checkstring(L, 1);
    const std::vector<Grammar::LemmaResult> results = getLemmatizer().analyze(text);

    lua_createtable(L, static_cast<int>(results.size()), 0);
    for (std::size_t i = 0; i < results.size(); ++i)
    {
      pushLemmaResult(L, results[i]);
      lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
  }

  static const luaL_Reg MorphMethodsLib[] = {
      {"lemma", Morph_lemma},
      {"analyze", Morph_analyze},
      {nullptr, nullptr}};

  void registerMorph(lua_State *L)
  {
    LOG_DEBUG("Registering Morph Lua bindings");
    lua_newtable(L);
    luaL_setfuncs(L, MorphMethodsLib, 0);
    lua_setglobal(L, "Morph");
  }
}
