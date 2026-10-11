/**
 * @file tst_lua_facade.cc
 * @brief LuaTableFacade return-value conversion (issue #266).
 *
 * The point of these tests is what happens on the WRONG type. Every stemmer
 * and inflector call funnels through getReturnValue<T>, and the failure mode
 * being fixed was not a wrong answer but a dead process: lua_tolstring
 * returning nullptr into std::string (UB), and luaL_checktype raising a raw
 * Lua error outside any protected frame, longjmp-ing across C++ frames and
 * skipping destructors.
 *
 * A test that only checked the happy path would have passed throughout. These
 * drive the conversions with deliberately mismatched types and require a
 * catchable LuaException — and, more importantly, require the process to be
 * alive and the facade still usable afterwards.
 *
 * Driven through the real embedded modules rather than an injected script:
 * that needs no lua_State access from the test binary (see #300) and exercises
 * the same call path the app uses.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "luabind/lua_facade.hh"

#include <string>
#include <vector>

namespace
{
using LuaScripting::LuaException;
using LuaScripting::LuaTableFacade;

// Deinflector.deinflect returns an array of tables; TextNormalize's
// normalisers return a string or nil. Both are pure Lua — no corpus required.
constexpr const char *kDeinflector = "Deinflector";
constexpr const char *kStemmer = "Stemmer";

TEST(LuaFacadeTest, ConvertsBooleanAndNumericPolicyAnswers)
{
    LuaTableFacade pos("PartsOfSpeech");
    EXPECT_TRUE(pos.callFunction<bool>("compatible", 0, std::string("Ichidan verb")));
    EXPECT_FALSE(pos.callFunction<bool>("compatible", 0, std::string("Godan verb")));
    EXPECT_EQ(pos.callFunction<int64_t>("jmdictScore", 2, std::string("Irregular verb")), 340);
    EXPECT_EQ(pos.callFunction<int64_t>("jmdictPriority", std::string("Particle")), 5);
}

TEST(LuaFacadeTest, ConvertsMatchingTypes)
{
    LuaTableFacade deinflector(kDeinflector);
    const auto results = deinflector.callFunction<std::vector<std::string>>("deinflect", std::string("食べた"));
    // Every element is a table, so none converts to a string — the point here
    // is that a table return reaches the vector path and comes back cleanly.
    EXPECT_TRUE(results.empty());

    LuaTableFacade stemmer(kStemmer);
    EXPECT_NO_THROW((void)stemmer.callFunction<std::string>("scanPrefix", std::string("食べた")));
}

TEST(LuaFacadeTest, NilBecomesDefaultNotAnError)
{
    // Documented behaviour: nil is a value, not a type error. A normaliser
    // returns nil when it changed nothing.
    LuaTableFacade normalize("TextNormalize");
    EXPECT_TRUE(normalize.callFunction<std::string>("composeVoicedMarks", std::string("abc")).empty());
}

TEST(LuaFacadeTest, TableWhereStringExpectedThrowsInsteadOfCrashing)
{
    // lua_tolstring returns nullptr for a table, and std::string(nullptr, len)
    // is undefined behaviour.
    LuaTableFacade deinflector(kDeinflector);
    EXPECT_THROW((void)deinflector.callFunction<std::string>("deinflect", std::string("食べた")), LuaException);
}

TEST(LuaFacadeTest, StringWhereTableExpectedThrowsInsteadOfLongjmp)
{
    // luaL_checktype raised a raw Lua error here, outside any protected frame:
    // longjmp across C++ frames, destructors skipped, process gone.
    LuaTableFacade stemmer(kStemmer);
    EXPECT_THROW((void)stemmer.callFunction<std::vector<std::string>>("scanPrefix", std::string("食べた")),
                 LuaException);
    EXPECT_THROW((void)stemmer.callFunction<std::vector<uint32_t>>("scanPrefix", std::string("食べた")), LuaException);
}

TEST(LuaFacadeTest, SurvivesAndKeepsWorkingAfterATypeError)
{
    // The real requirement: a type error is recoverable. Had it unwound as a
    // Lua longjmp, this test would not reach its second call — the process
    // would already be gone.
    LuaTableFacade deinflector(kDeinflector);
    EXPECT_THROW((void)deinflector.callFunction<std::string>("deinflect", std::string("食べた")), LuaException);

    LuaTableFacade stemmer(kStemmer);
    EXPECT_NO_THROW((void)stemmer.callFunction<std::string>("scanPrefix", std::string("食べる")));

    // And the same facade instance still works after its own failure.
    EXPECT_THROW((void)deinflector.callFunction<std::string>("deinflect", std::string("読んだ")), LuaException);
    // conditionNames(0): the empty list, through the same facade.
    EXPECT_TRUE(deinflector.callFunction<std::vector<std::string>>("conditionNames", 0).empty());
}

TEST(LuaFacadeTest, RepeatedTypeErrorsDoNotAccumulateState)
{
    // A conversion that throws mid-way through a table traversal leaves values
    // on the Lua stack unless it unwinds cleanly. Looping makes any leak show
    // up as a failure rather than as slow growth nobody notices.
    LuaTableFacade deinflector(kDeinflector);
    for (int32_t i = 0; i < 200; ++i)
    {
        EXPECT_THROW((void)deinflector.callFunction<std::string>("deinflect", std::string("食べた")), LuaException);
    }
    // conditionNames(0): the empty list, through the same facade.
    EXPECT_TRUE(deinflector.callFunction<std::vector<std::string>>("conditionNames", 0).empty());
}
} // anonymous namespace
