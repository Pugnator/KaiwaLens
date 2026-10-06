#include "kaiwalens.hh"
#include "luabind/lua_bind.hh"
#include "logger/log.hpp"
#include <cstdint>
#include <utility>
#include "metrics/profiler.hh"
#include "nihongo/grammar/word_analyzer.hh"

#include <cstdlib>

namespace LuaScripting
{
namespace
{
constexpr const char *INFLECTOR_METATABLE = "Kaiwa.Grammar.Inflector";

/// luaL_error unwinds to the Lua VM and never returns; saying so here lets
/// every caller of checkInflector see that what it gets is never null.
[[noreturn]] void raiseLuaError(lua_State *L, const char *message)
{
    luaL_error(L, "%s", message);
    std::abort();
}

Grammar::BaseInflector *checkInflector(lua_State *L)
{
    auto *raw = luaL_checkudata(L, 1, INFLECTOR_METATABLE);
    if (!raw)
    {
        raiseLuaError(L, "Invalid Grammar inflector userdata");
    }
    auto **ud = static_cast<Grammar::BaseInflector **>(raw); // NOSONAR — raw proven non-null by guard above
    if (!*ud)
    {
        raiseLuaError(L, "Invalid Grammar inflector userdata (null object)");
    }
    return *ud;
}

template <typename Inflector> int32_t createInflector(lua_State *L)
{
    RECORD_CALL();
    auto **ud = static_cast<Grammar::BaseInflector **>(lua_newuserdatauv(L, sizeof(Grammar::BaseInflector *), 0));
    try
    {
        *ud = new Inflector();
    }
    catch (const std::exception &e) // NOSONAR — Lua VM boundary
    {
        *ud = nullptr;
        return luaL_error(L, "Failed to create Grammar inflector: %s", e.what());
    }

    luaL_getmetatable(L, INFLECTOR_METATABLE);
    lua_setmetatable(L, -2);
    return 1;
}

void pushString(lua_State *L, const std::string &value)
{
    lua_pushlstring(L, value.c_str(), value.size());
}
} // namespace

static int32_t Grammar_createIchidan(lua_State *L)
{
    return createInflector<Grammar::IchidanInflector>(L);
}

static int32_t Grammar_createGodan(lua_State *L)
{
    return createInflector<Grammar::GodanInflector>(L);
}

static int32_t Grammar_createCopula(lua_State *L)
{
    return createInflector<Grammar::CopulaInflector>(L);
}

static int32_t Grammar_createAdjective(lua_State *L)
{
    return createInflector<Grammar::AdjectiveInflector>(L);
}

static int32_t Grammar_createAdverb(lua_State *L)
{
    return createInflector<Grammar::AdverbInflector>(L);
}

static int32_t Grammar_createAny(lua_State *L)
{
    RECORD_CALL();
    const char *plainForm = luaL_checkstring(L, 1);
    Grammar::AnyInflector anyInflector(plainForm);
    auto ptr = anyInflector.createInflector();
    if (!ptr)
    {
        return luaL_error(L, "Failed to resolve inflector for the given plain form");
    }

    auto **ud = static_cast<Grammar::BaseInflector **>(lua_newuserdatauv(L, sizeof(Grammar::BaseInflector *), 0));
    *ud = ptr.release();

    luaL_getmetatable(L, INFLECTOR_METATABLE);
    lua_setmetatable(L, -2);
    return 1;
}

static int32_t Grammar_inflector_gc(lua_State *L)
{
    RECORD_CALL();
    if (auto **ud = static_cast<Grammar::BaseInflector **>(luaL_checkudata(L, 1, INFLECTOR_METATABLE)); ud && *ud)
    {
        delete *ud;
        *ud = nullptr;
    }
    return 0;
}

static int32_t Grammar_inflector_plainForm(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    const char *plainForm = luaL_checkstring(L, 2);
    self->plainForm(plainForm);
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_presentNegative(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->presentNegative();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_presentPlain(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->presentPlain();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_pastPlain(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->pastPlain();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_pastNegative(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->pastNegative();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_presentNegativeContinuous(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->presentNegativeContinous();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_presumptiveVolitional(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->presumptiveVolitional();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_pastPresumptive(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->pastPresumptive();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_passive(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->passive();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_potential(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->potential();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_causative(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->causative();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_causativePassive(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->causativePassive();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_politeForm(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->politeForm();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_desire(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->desire();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_easyToDo(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->easyToDo();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_difficultyToDo(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->difficultyToDo();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_excessiveness(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->excessiveness();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_simultaneous(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->simultaneous();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_politeImperative(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->politeImparative();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_negative(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->negative();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_past(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->past();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_conjunctive(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->conjunctive();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_imperative(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->imperative();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_restart(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    self->restart();
    lua_pushvalue(L, 1);
    return 1;
}

static int32_t Grammar_inflector_toString(lua_State *L)
{
    RECORD_CALL();
    auto *self = checkInflector(L);
    auto value = self->String();
    pushString(L, value);
    return 1;
}

/**
 * @brief Analyze a Japanese word and return comprehensive grammatical information
 *
 * Lua API: Grammar.analyzeWord(word) -> result_table
 *
 * @param L Lua state
 *   Stack[1]: Japanese word to analyze (string)
 * @return Number of return values (1: result table or nil on error)
 *
 * Result table structure:
 * {
 *   input = "食べた",
 *   dictionary_form = "食べる",
 *   pos = "Ichidan verb",
 *   conjugation = {
 *     tense = "past",
 *     polarity = "positive",
 *     formality = "plain",
 *     form_type = "plain past"
 *   },
 *   conjugation_table = {
 *     {form = "dictionary form", conjugation = "食べる"},
 *     {form = "plain past", conjugation = "食べた"},
 *     ...
 *   },
 *   confidence = 1.0,  -- optional
 *   note = ""          -- optional
 * }
 */
static int32_t Grammar_analyzeWord(lua_State *L)
{
    RECORD_CALL();
    const char *word = luaL_checkstring(L, 1);

    try
    {
        // Create analyzer and perform analysis
        Grammar::WordAnalyzer analyzer;
        auto result = analyzer.analyze(word);

        // Create result table
        lua_newtable(L);

        // Set input field
        pushString(L, result.input);
        lua_setfield(L, -2, "input");

        // Set dictionary_form field
        pushString(L, result.dictionary_form);
        lua_setfield(L, -2, "dictionary_form");

        // Set pos field
        pushString(L, result.pos);
        lua_setfield(L, -2, "pos");

        // Set conjugation field (optional, nested table)
        if (result.conjugation.has_value())
        {
            lua_newtable(L);
            const auto &conj = result.conjugation.value();

            pushString(L, conj.tense);
            lua_setfield(L, -2, "tense");

            pushString(L, conj.polarity);
            lua_setfield(L, -2, "polarity");

            pushString(L, conj.formality);
            lua_setfield(L, -2, "formality");

            pushString(L, conj.form_type);
            lua_setfield(L, -2, "form_type");

            lua_setfield(L, -2, "conjugation");
        }
        else
        {
            lua_pushnil(L);
            lua_setfield(L, -2, "conjugation");
        }

        // Set conjugation_table field (array of tables)
        lua_newtable(L);
        for (size_t i = 0; i < result.conjugation_table.size(); ++i)
        {
            lua_newtable(L);
            const auto &form = result.conjugation_table[i];

            pushString(L, form.form_label);
            lua_setfield(L, -2, "form");

            pushString(L, form.conjugation);
            lua_setfield(L, -2, "conjugation");

            lua_rawseti(L, -2, static_cast<lua_Integer>(i) + 1); // Lua arrays are 1-indexed
        }
        lua_setfield(L, -2, "conjugation_table");

        // Set confidence field (optional)
        if (result.confidence.has_value())
        {
            lua_pushnumber(L, static_cast<lua_Number>(result.confidence.value()));
            lua_setfield(L, -2, "confidence");
        }
        else
        {
            lua_pushnil(L);
            lua_setfield(L, -2, "confidence");
        }

        // Set note field
        pushString(L, result.note);
        lua_setfield(L, -2, "note");

        return 1; // Return result table
    }
    catch (const std::exception &e) // NOSONAR — Lua VM boundary
    {
        return luaL_error(L, "Failed to analyze word: %s", e.what());
    }
}

static const luaL_Reg Grammar_inflectorMethods[] = {
    {"__gc", Grammar_inflector_gc},
    {"plainForm", Grammar_inflector_plainForm},
    {"presentNegative", Grammar_inflector_presentNegative},
    {"presentPlain", Grammar_inflector_presentPlain},
    {"pastPlain", Grammar_inflector_pastPlain},
    {"pastNegative", Grammar_inflector_pastNegative},
    {"presentNegativeContinuous", Grammar_inflector_presentNegativeContinuous},
    {"presumptiveVolitional", Grammar_inflector_presumptiveVolitional},
    {"pastPresumptive", Grammar_inflector_pastPresumptive},
    {"passive", Grammar_inflector_passive},
    {"potential", Grammar_inflector_potential},
    {"causative", Grammar_inflector_causative},
    {"causativePassive", Grammar_inflector_causativePassive},
    {"politeForm", Grammar_inflector_politeForm},
    {"desire", Grammar_inflector_desire},
    {"easyToDo", Grammar_inflector_easyToDo},
    {"difficultyToDo", Grammar_inflector_difficultyToDo},
    {"excessiveness", Grammar_inflector_excessiveness},
    {"simultaneous", Grammar_inflector_simultaneous},
    {"politeImperative", Grammar_inflector_politeImperative},
    {"negative", Grammar_inflector_negative},
    {"past", Grammar_inflector_past},
    {"conjunctive", Grammar_inflector_conjunctive},
    {"imperative", Grammar_inflector_imperative},
    {"restart", Grammar_inflector_restart},
    {"toString", Grammar_inflector_toString},
    {nullptr, nullptr}};

static const luaL_Reg Grammar_functions[] = {{"createIchidanInflector", Grammar_createIchidan},
                                             {"createGodanInflector", Grammar_createGodan},
                                             {"createCopulaInflector", Grammar_createCopula},
                                             {"createAdjectiveInflector", Grammar_createAdjective},
                                             {"createAdverbInflector", Grammar_createAdverb},
                                             {"createAnyInflector", Grammar_createAny},
                                             {"analyzeWord", Grammar_analyzeWord},
                                             {nullptr, nullptr}};

void registerGrammar(lua_State *L)
{
    luaL_newmetatable(L, INFLECTOR_METATABLE);
    luaL_setfuncs(L, Grammar_inflectorMethods, 0);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);

    luaL_newlib(L, Grammar_functions);

    lua_newtable(L);
    using enum Grammar::InflectorType;
    lua_pushinteger(L, static_cast<lua_Integer>(std::to_underlying(Ichidan)));
    lua_setfield(L, -2, "Ichidan");
    lua_pushinteger(L, static_cast<lua_Integer>(std::to_underlying(Godan)));
    lua_setfield(L, -2, "Godan");
    lua_pushinteger(L, static_cast<lua_Integer>(std::to_underlying(Copula)));
    lua_setfield(L, -2, "Copula");
    lua_pushinteger(L, static_cast<lua_Integer>(std::to_underlying(Adjective)));
    lua_setfield(L, -2, "Adjective");
    lua_pushinteger(L, static_cast<lua_Integer>(std::to_underlying(Adverb)));
    lua_setfield(L, -2, "Adverb");
    lua_setfield(L, -2, "InflectorType");

    lua_setglobal(L, "Grammar");
    // Note: lua_setglobal already pops the table, don't pop again!
}
} // namespace LuaScripting
