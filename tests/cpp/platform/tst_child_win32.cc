/**
 * @file tst_child_win32.cc
 * @brief A program with pipes on its input and output on Windows (spec 065,
 * W1): tst_child.cc's cases against child_helper, which stands in for cat, sh
 * and sleep, and two that only Windows needs proven - arguments quoted for
 * the C runtime, and bytes that pass through unchanged.
 */

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "kaiwa/platform/child.hh"

using namespace Kaiwa::Platform;

#ifndef KAIWA_CHILD_HELPER
#error "tests/CMakeLists.txt defines KAIWA_CHILD_HELPER as the helper's path"
#endif

namespace
{
const std::string kHelper = KAIWA_CHILD_HELPER;
} // namespace

TEST(Child, WhatIsWrittenComesBackALineAtATime)
{
    auto cat = Child::start(kHelper, {});
    ASSERT_NE(cat, nullptr) << Child::lastError();
    // A Windows line end as well as a POSIX one: readLine takes both.
    const std::string text = "one\r\n\xE4\xBA\x8C\xE8\xA1\x8C\xE7\x9B\xAE\n"; // 二行目
    ASSERT_TRUE(cat->write(text.data(), text.size()));
    std::string line;
    ASSERT_TRUE(cat->readLine(line));
    EXPECT_EQ(line, "one");
    ASSERT_TRUE(cat->readLine(line));
    EXPECT_EQ(line, "\xE4\xBA\x8C\xE8\xA1\x8C\xE7\x9B\xAE");
}

TEST(Child, ClosingTheInputEndsTheProgramAndItsOutput)
{
    auto cat = Child::start(kHelper, {});
    ASSERT_NE(cat, nullptr) << Child::lastError();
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
    auto program = Child::start(kHelper, {"exit", "7"});
    ASSERT_NE(program, nullptr) << Child::lastError();
    EXPECT_EQ(program->wait(), 7);
}

TEST(Child, AProgramThatDoesNotExistIsRefusedWithAReason)
{
    EXPECT_EQ(Child::start("C:\\no\\such\\program.exe", {}), nullptr);
    EXPECT_FALSE(Child::lastError().empty());
}

TEST(Child, WritingToAProgramThatHasGoneFailsInsteadOfKillingUs)
{
    auto program = Child::start(kHelper, {"exit", "0"});
    ASSERT_NE(program, nullptr) << Child::lastError();
    program->wait();
    const std::string big(1 << 20, 'x');
    EXPECT_FALSE(program->write(big.data(), big.size()));
}

TEST(Child, DestroyingOneThatIsStillRunningEndsIt)
{
    auto sleeper = Child::start(kHelper, {"sleep", "60"});
    ASSERT_NE(sleeper, nullptr) << Child::lastError();
    const auto began = std::chrono::steady_clock::now();
    sleeper.reset(); // must return after its second, not wait a minute
    EXPECT_LT(std::chrono::steady_clock::now() - began, std::chrono::seconds(10));
}

// The C runtime splits the command line by its own rules: a path with a
// space, a quote, a backslash before a quote or at the end, and a Japanese
// folder name (a user name in Cyrillic or kana is common) must each arrive
// as the one argument it was.
TEST(Child, ArgumentsArriveAsTheyWereGiven)
{
    const std::vector<std::string> args = {
        "plain",
        "with space",
        "",
        "say \"hi\"",
        "C:\\models\\",
        "C:\\models with space\\",
        "back\\\\slash\\\"quote",
        "C:\\\xE3\x83\xA2\xE3\x83\x87\xE3\x83\xAB\\\xD0\x98\xD0\xB2\xD0\xB0\xD0\xBD", // C:\モデル\Иван
    };
    std::vector<std::string> request = {"args"};
    request.insert(request.end(), args.begin(), args.end());
    auto program = Child::start(kHelper, request);
    ASSERT_NE(program, nullptr) << Child::lastError();
    for (const auto &expected : args)
    {
        std::string line;
        ASSERT_TRUE(program->readLine(line)) << "ended before '" << expected << "'";
        EXPECT_EQ(line, expected);
    }
    EXPECT_EQ(program->wait(), 0);
}

// The speech helper is sent 16-bit audio: every byte value, CR, LF and
// Ctrl-Z included, must reach it and come back as it was.
TEST(Child, BytesPassThroughUnchanged)
{
    auto cat = Child::start(kHelper, {});
    ASSERT_NE(cat, nullptr) << Child::lastError();
    std::string bytes;
    for (int32_t round = 0; round < 64; ++round)
    {
        for (int32_t value = 0; value < 256; ++value)
        {
            if (value != '\n')
            {
                bytes.push_back(static_cast<char>(value));
            }
        }
    }
    // Ends on 0xFF, not '\r', so readLine has no line end of its own to take.
    const std::string sent = bytes + "\n";
    // Read while writing, as the speech helper is used: 16 KB written before
    // anything is read fills both pipes, and each side then waits for the
    // other for ever.
    std::string line;
    bool read = false;
    std::thread reader([&] { read = cat->readLine(line); });
    const bool wrote = cat->write(sent.data(), sent.size());
    reader.join();
    ASSERT_TRUE(wrote);
    ASSERT_TRUE(read);
    EXPECT_EQ(line.size(), bytes.size());
    EXPECT_EQ(line, bytes);
}
