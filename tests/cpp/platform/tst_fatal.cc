/**
 * @file tst_fatal.cc
 * @brief An error nothing else handled is told, not crashed on (owner,
 * 2026-09-28): what main()'s guard does with an exception that reaches it.
 * The terminate path is the same finish, reached from std::terminate; it
 * ends the process, so it is checked by hand (`--test-fatal`).
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/fatal.hh"

#include <exception>
#include <stdexcept>
#include <string>

using namespace Kaiwa::Platform;

namespace
{
class FatalTest : public ::testing::Test
{
  protected:
    std::terminate_handler previous_ = std::get_terminate();
    std::string told_;
    int32_t dumps_ = 0;

    void SetUp() override
    {
        Fatal::install([this](const std::string &detail) { told_ = detail; }, [this] { ++dumps_; });
    }

    void TearDown() override
    {
        std::set_terminate(previous_);
    }
};
} // namespace

TEST_F(FatalTest, MainsWorkPassesItsExitCodeThrough)
{
    EXPECT_EQ(Fatal::guard([] { return 0; }), 0);
    EXPECT_EQ(Fatal::guard([] { return 7; }), 7);
    EXPECT_TRUE(told_.empty());
    EXPECT_EQ(dumps_, 0);
}

TEST_F(FatalTest, AnExceptionThatReachesMainIsToldAndDumped)
{
    const int32_t code = Fatal::guard([]() -> int32_t { throw std::runtime_error("the corpus is locked"); });
    EXPECT_EQ(code, 1);
    EXPECT_EQ(told_, "the corpus is locked");
    EXPECT_EQ(dumps_, 1);
}

TEST_F(FatalTest, AnythingThrownIsNamedSomehow)
{
    EXPECT_EQ(Fatal::guard([]() -> int32_t { throw 42; }), 1);
    EXPECT_EQ(told_, "an error of an unknown kind");
}

TEST_F(FatalTest, ItIsToldOnlyOnce)
{
    (void)Fatal::guard([]() -> int32_t { throw std::runtime_error("first"); });
    (void)Fatal::guard([]() -> int32_t { throw std::runtime_error("second"); });
    EXPECT_EQ(told_, "first");
    EXPECT_EQ(dumps_, 1);
}

TEST(FatalDescribe, NoExceptionIsSaidPlainly)
{
    EXPECT_NE(Fatal::describe(nullptr).find("std::terminate"), std::string::npos);
}
