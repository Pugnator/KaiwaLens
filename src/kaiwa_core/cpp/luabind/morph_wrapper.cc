/**
 * @file morph_wrapper.cc
 * @brief Lua bindings for Grammar::Lemmatizer.
 *
 * Exposes a global `Morph` table with:
 *   - `Morph.lemma(word)`    → string (dictionary form, or word itself if OOV)
 *   - `Morph.analyze(text)`  → array of { surface, lemma, reading, pos,
 *                               conj_type, conj_form, found, via_fallback }
 *   - `Morph.hasJoins()`     → whether the corpus carries UniDic's joining
 *                               costs, which analyze() then weighs (spec 033)
 *   - `Morph.analyzeByWordCosts(text)` → analyze() by word costs alone, as it
 *                               chose before them
 *   - `Morph.readings(text, margin)` → the readings costing at most margin
 *                               more than the best, cheapest first: array of
 *                               { cost, morphemes = array as analyze() }
 *                               (spec 037)
 */

#include "dict_search.hh"
#include "luabind/morph.hh"
#include "nihongo/grammar/lemmatizer.hh"
#include "nihongo/grammar/unidic_lemmatizer_source.hh"
#include "nihongo/grammar/stemmer.hh"
#include <cstdint>
#include <luabind/lua_bind.hh>
#include "logger/log.hpp"
#include "metrics/profiler.hh"

namespace LuaScripting
{
namespace
{
static std::shared_ptr<Search::DictSearch> &getMorphDictSearch()
{
    // Issue #269: one process-wide corpus connection for every binding.
    return Search::DictSearch::sharedInstance();
}

static Grammar::UniDicLemmatizerSource &getUniDicSource()
{
    static Grammar::UniDicLemmatizerSource src(getMorphDictSearch()->unidict.get()); // NOSONAR
    return src;
}

// How deep this thread is inside a Morph call made from Lua. The lemmatizer's
// fallback for a surface the dictionary lacks asks the stemmer (Lua), and
// the stemmer asks the analyser (Morph, 2026-10-03: the near readings decide
// a word's dictionary form); for a surface neither knows (a lone small kana,
// ゃ, at the start of a cut line) the two called each other until the C
// stack ended, in 0.80.2. Inside a call from Lua the fallback stays out: the
// stemmer is already the one asking.
static thread_local int32_t g_fromLua = 0;

struct FromLua
{
    FromLua()
    {
        ++g_fromLua;
    }
    ~FromLua()
    {
        --g_fromLua;
    }
    FromLua(const FromLua &) = delete;
    FromLua &operator=(const FromLua &) = delete;
};

static Grammar::Lemmatizer &getLemmatizer()
{
    // The fallback for a surface UniDic lacks: the stemmer's, when the
    // surface can be an inflected form at all. Which surfaces can is Lua's
    // (Stemmer.stemIfInflected), asked without stemming the surface first;
    // most such surfaces are names in kanji or katakana, never inflected.
    static Grammar::Lemmatizer lem( // NOSONAR
        getUniDicSource(),
        [](std::string_view s) -> std::string
        {
            if (s.empty() || g_fromLua > 0)
            {
                return {};
            }
            return Grammar::BaseStemmer::stemIfInflected(std::string(s));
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
} // namespace

Grammar::Lemmatizer &sharedLemmatizer()
{
    return getLemmatizer();
}

static int32_t Morph_lemma(lua_State *L)
{
    RECORD_CALL();
    const FromLua guard;
    const char *word = luaL_checkstring(L, 1);
    const Grammar::LemmaResult r = getLemmatizer().lemmatize(word);
    lua_pushstring(L, r.lemma.c_str());
    return 1;
}

static int32_t Morph_analyze(lua_State *L)
{
    RECORD_CALL();
    const FromLua guard;
    const char *text = luaL_checkstring(L, 1);
    const std::vector<Grammar::LemmaResult> results = getLemmatizer().analyze(text);

    lua_createtable(L, static_cast<int32_t>(results.size()), 0);
    for (std::size_t i = 0; i < results.size(); ++i)
    {
        pushLemmaResult(L, results[i]);
        lua_rawseti(L, -2, static_cast<int32_t>(i + 1));
    }
    return 1;
}

static int32_t Morph_analyzeByWordCosts(lua_State *L)
{
    RECORD_CALL();
    const FromLua guard;
    const char *text = luaL_checkstring(L, 1);
    const std::vector<Grammar::LemmaResult> results = getLemmatizer().analyzeByWordCosts(text);
    lua_createtable(L, static_cast<int32_t>(results.size()), 0);
    for (std::size_t i = 0; i < results.size(); ++i)
    {
        pushLemmaResult(L, results[i]);
        lua_rawseti(L, -2, static_cast<int32_t>(i + 1));
    }
    return 1;
}

static int32_t Morph_readings(lua_State *L)
{
    RECORD_CALL();
    const FromLua guard;
    const char *text = luaL_checkstring(L, 1);
    const lua_Integer margin = luaL_checkinteger(L, 2);
    const std::vector<Grammar::Lemmatizer::Reading> readings =
        getLemmatizer().readings(text, static_cast<std::int64_t>(margin));
    lua_createtable(L, static_cast<int32_t>(readings.size()), 0);
    for (std::size_t i = 0; i < readings.size(); ++i)
    {
        lua_createtable(L, 0, 2);
        lua_pushinteger(L, static_cast<lua_Integer>(readings[i].cost));
        lua_setfield(L, -2, "cost");
        lua_createtable(L, static_cast<int32_t>(readings[i].morphemes.size()), 0);
        for (std::size_t m = 0; m < readings[i].morphemes.size(); ++m)
        {
            pushLemmaResult(L, readings[i].morphemes[m]);
            lua_rawseti(L, -2, static_cast<int32_t>(m + 1));
        }
        lua_setfield(L, -2, "morphemes");
        lua_rawseti(L, -2, static_cast<int32_t>(i + 1));
    }
    return 1;
}

static int32_t Morph_hasJoins(lua_State *L)
{
    RECORD_CALL();
    lua_pushboolean(L, getUniDicSource().hasJoins() ? 1 : 0);
    return 1;
}

static const luaL_Reg MorphMethodsLib[] = {
    {"lemma", Morph_lemma},       {"analyze", Morph_analyze},   {"analyzeByWordCosts", Morph_analyzeByWordCosts},
    {"readings", Morph_readings}, {"hasJoins", Morph_hasJoins}, {nullptr, nullptr}};

void registerMorph(lua_State *L)
{
    LOG_DEBUG("Registering Morph Lua bindings");
    lua_newtable(L);
    luaL_setfuncs(L, MorphMethodsLib, 0);
    lua_setglobal(L, "Morph");
}
} // namespace LuaScripting
