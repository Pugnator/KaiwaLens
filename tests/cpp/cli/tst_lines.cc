/**
 * @file tst_lines.cc
 * @brief How kaiwa_cli reads its input lines (spec 038 T004,
 * contracts/protocol.md): CR LF and LF alike, a byte-order mark at the start
 * skipped, an over-long line skipped and reported, a last line without its
 * newline not a line.
 */

#include <gtest/gtest.h>

#include "lines.hh"

#include <sstream>
#include <string>

using KaiwaCli::LineReader;

TEST(Lines, CrLfAndBomAndPartialLast)
{
    std::istringstream in(std::string("\xEF\xBB\xBF") + "first\r\n" + "second\n" + "\n" + std::string(40, 'x') + "\n" +
                          "after\r\n" + "partial");
    LineReader reader(in, 32);
    std::string line;

    ASSERT_EQ(reader.next(line), LineReader::Status::Line);
    EXPECT_EQ(line, "first") << "the BOM and the CR are not part of the line";
    ASSERT_EQ(reader.next(line), LineReader::Status::Line);
    EXPECT_EQ(line, "second");
    ASSERT_EQ(reader.next(line), LineReader::Status::Line);
    EXPECT_EQ(line, "") << "an empty line is a line; the caller skips it";
    EXPECT_EQ(reader.next(line), LineReader::Status::TooLong);
    ASSERT_EQ(reader.next(line), LineReader::Status::Line);
    EXPECT_EQ(line, "after") << "the reader recovers after an over-long line";
    EXPECT_EQ(reader.next(line), LineReader::Status::End) << "a last line without a newline is not a line";
    EXPECT_EQ(reader.next(line), LineReader::Status::End);
}

TEST(Lines, ABomOnlyAtTheStart)
{
    std::istringstream in(std::string("one\n") + "\xEF\xBB\xBF" + "two\n");
    LineReader reader(in);
    std::string line;
    ASSERT_EQ(reader.next(line), LineReader::Status::Line);
    EXPECT_EQ(line, "one");
    ASSERT_EQ(reader.next(line), LineReader::Status::Line);
    EXPECT_EQ(line, "\xEF\xBB\xBFtwo") << "a BOM after the start is text, not skipped";
}

TEST(Lines, WriteLineFlushes)
{
    std::ostringstream out;
    KaiwaCli::writeLine(out, "{\"v\":1}\n");
    EXPECT_EQ(out.str(), "{\"v\":1}\n");
}
