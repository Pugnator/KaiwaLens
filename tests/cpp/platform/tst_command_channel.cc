/**
 * @file tst_command_channel.cc
 * @brief The command channel's grammar (spec 026 T010,
 * contracts/command-channel.md).
 *
 * A desktop's keyboard settings run `kaiwa_app --capture`, which forwards
 * one line to the running copy. The line is the only thing that crosses
 * between processes, so what it may be is stated exactly: one UTF-8 line,
 * words separated by single spaces, at most 1 KiB, newline-terminated.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/instance.hpp"

#include <string>

using namespace Kaiwa::Platform;

TEST(CommandChannel, AKnownCommandParses)
{
    const auto c = parseCommandLine("capture\n");
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->command, "capture");
    EXPECT_TRUE(c->args.empty());
}

TEST(CommandChannel, ArgumentsFollowTheCommand)
{
    const auto c = parseCommandLine("activate --updated-from 0.60.39\n");
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->command, "activate");
    ASSERT_EQ(c->args.size(), 2u);
    EXPECT_EQ(c->args[0], "--updated-from");
    EXPECT_EQ(c->args[1], "0.60.39");
}

TEST(CommandChannel, ALineWithoutItsNewlineIsIncomplete)
{
    EXPECT_FALSE(parseCommandLine("capture").has_value()) << "a sender that died mid-line sent nothing";
}

TEST(CommandChannel, AnOversizeLineIsRefused)
{
    const std::string huge = std::string(1025, 'a') + "\n";
    EXPECT_FALSE(parseCommandLine(huge).has_value());
    const std::string fits = "capture " + std::string(1024 - 8 - 1, 'a') + "\n";
    ASSERT_EQ(fits.size(), 1024u);
    EXPECT_TRUE(parseCommandLine(fits).has_value());
}

TEST(CommandChannel, EmptyAndControlCharactersAreRefused)
{
    EXPECT_FALSE(parseCommandLine("\n").has_value());
    EXPECT_FALSE(parseCommandLine("cap\x01ture\n").has_value());
    EXPECT_FALSE(parseCommandLine("capture\nquit\n").has_value()) << "one line per connection";
}

TEST(CommandChannel, TheVocabularyIsTheContracts)
{
    for (const char *known : {"activate", "capture", "menu", "quit", "ping"})
    {
        EXPECT_TRUE(isKnownCommand(known)) << known;
    }
    EXPECT_FALSE(isKnownCommand("rm"));
    EXPECT_FALSE(isKnownCommand("Capture")) << "case is part of the word";
    // An unknown command still PARSES: the channel answers it with
    // "error unknown-command" rather than dropping the connection.
    ASSERT_TRUE(parseCommandLine("rm -rf\n").has_value());
    EXPECT_FALSE(isKnownCommand(parseCommandLine("rm -rf\n")->command));
}
