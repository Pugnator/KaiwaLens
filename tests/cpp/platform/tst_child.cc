/**
 * @file tst_child.cc
 * @brief A program with pipes on its input and output (spec 065), against a
 * real one: cat, which gives back what it is sent.
 */

#include <gtest/gtest.h>

#include <string>

#include "kaiwa/platform/child.hh"

using namespace Kaiwa::Platform;

TEST(Child, WhatIsWrittenComesBackALineAtATime)
{
    auto cat = Child::start("/bin/cat", {});
    ASSERT_NE(cat, nullptr) << Child::lastError();
    const std::string text = "one\n二行目\n";
    ASSERT_TRUE(cat->write(text.data(), text.size()));
    std::string line;
    ASSERT_TRUE(cat->readLine(line));
    EXPECT_EQ(line, "one");
    ASSERT_TRUE(cat->readLine(line));
    EXPECT_EQ(line, "二行目");
}

TEST(Child, ClosingTheInputEndsTheProgramAndItsOutput)
{
    auto cat = Child::start("/bin/cat", {});
    ASSERT_NE(cat, nullptr);
    const std::string last = "no newline at the end";
    ASSERT_TRUE(cat->write(last.data(), last.size()));
    cat->closeInput();
    std::string line;
    ASSERT_TRUE(cat->readLine(line)); // an unfinished last line is still a line
    EXPECT_EQ(line, last);
    EXPECT_FALSE(cat->readLine(line));
    EXPECT_EQ(cat->wait(), 0);
}

TEST(Child, TheExitStatusIsTheProgramsOwn)
{
    auto sh = Child::start("/bin/sh", {"-c", "exit 7"});
    ASSERT_NE(sh, nullptr);
    EXPECT_EQ(sh->wait(), 7);
}

TEST(Child, AProgramThatDoesNotExistIsRefusedWithAReason)
{
    EXPECT_EQ(Child::start("/no/such/program", {}), nullptr);
    EXPECT_FALSE(Child::lastError().empty());
}

TEST(Child, WritingToAProgramThatHasGoneFailsInsteadOfKillingUs)
{
    auto sh = Child::start("/bin/sh", {"-c", "exit 0"});
    ASSERT_NE(sh, nullptr);
    sh->wait();
    const std::string big(1 << 20, 'x');
    EXPECT_FALSE(sh->write(big.data(), big.size()));
}

TEST(Child, DestroyingOneThatIsStillRunningEndsIt)
{
    auto sleeper = Child::start("/bin/sleep", {"60"});
    ASSERT_NE(sleeper, nullptr);
    sleeper.reset(); // must return (after its second), not wait a minute
    SUCCEED();
}
