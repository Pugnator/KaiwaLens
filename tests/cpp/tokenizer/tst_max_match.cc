/**
 * @file tst_max_match.cc
 * @brief Unit tests for the forward Maximum Matching algorithm (mock dictionary).
 *
 * Written test-first (RED) before tokenizer.cc implementation. Covers tasks
 * E001 (basic segmentation) and E002 (longest match), plus offset/limit/known cases.
 */

#include <gtest/gtest.h>

#include "mock_dict.hpp"
#include "nihongo/tokenizer.hpp"

using Tokenizer::MaxMatchTokenizer;
using Tokenizer::Options;

// K1
TEST(MaxMatch, EmptyInput)
{
    MockDict dict{U"学生"};
    MaxMatchTokenizer tk(dict);
    EXPECT_TRUE(tk.tokenize("").empty());
}

// K2
TEST(MaxMatch, SingleKnownWord)
{
    MockDict dict{U"学生"};
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("学生");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].text, "学生");
    EXPECT_TRUE(t[0].known);
}

// K3 (E001)
TEST(MaxMatch, BasicSentence)
{
    MockDict dict{U"私", U"は", U"学生", U"です"};
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("私は学生です");
    ASSERT_EQ(t.size(), 4u);
    EXPECT_EQ(t[0].text, "私");
    EXPECT_EQ(t[1].text, "は");
    EXPECT_EQ(t[2].text, "学生");
    EXPECT_EQ(t[3].text, "です");
}

// K4 (E002)
TEST(MaxMatch, LongestMatchWins)
{
    MockDict dict{U"東京", U"都", U"東京都"};
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("東京都");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].text, "東京都");
}

// K5
TEST(MaxMatch, FallsBackToParts)
{
    MockDict dict{U"東京", U"都"};
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("東京都");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].text, "東京");
    EXPECT_EQ(t[1].text, "都");
}

// K7 — offsets are codepoints, not bytes (私 is 3 UTF-8 bytes)
TEST(MaxMatch, CodepointOffsets)
{
    MockDict dict{U"私", U"は"};
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("私は");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].start, 0u);
    EXPECT_EQ(t[0].end, 1u);
    EXPECT_EQ(t[1].start, 1u);
    EXPECT_EQ(t[1].end, 2u);
}

// K8 — max_word_length bounds the longest candidate
TEST(MaxMatch, MaxWordLengthBounds)
{
    MockDict dict{U"あいうえお"};
    Options opts;
    opts.max_word_length = 4;
    MaxMatchTokenizer tk(dict, opts);
    auto t = tk.tokenize("あいうえお");
    for (const auto &tok : t)
    {
        EXPECT_FALSE(tok.known); // 5-char word can't match with limit 4
    }
}

// K9
TEST(MaxMatch, KnownFlagAndDictId)
{
    MockDict dict{U"学生"};
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("学生");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_TRUE(t[0].known);
    EXPECT_TRUE(t[0].dict_id.has_value());
}

// K10 (C003) — words() convenience
TEST(MaxMatch, WordsConvenience)
{
    MockDict dict{U"私", U"は", U"学生", U"です"};
    MaxMatchTokenizer tk(dict);
    auto w = tk.words("私は学生です");
    ASSERT_EQ(w.size(), 4u);
    EXPECT_EQ(w[0], "私");
    EXPECT_EQ(w[1], "は");
    EXPECT_EQ(w[2], "学生");
    EXPECT_EQ(w[3], "です");
}
