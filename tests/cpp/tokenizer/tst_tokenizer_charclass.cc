/**
 * @file tst_tokenizer_charclass.cc
 * @brief Character-class handling and pass-through tests (task A004 / E003).
 */

#include <gtest/gtest.h>

#include "mock_dict.hpp"
#include "nihongo/tokenizer.hpp"

using Tokenizer::CharClass;
using Tokenizer::MaxMatchTokenizer;

// C1 (E003) — digits / latin / punctuation pass through, whitespace is skipped
TEST(TokenizerCharClass, LatinDigitPunctPassThrough)
{
    MockDict dict({});
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("1 apple。");
    ASSERT_EQ(t.size(), 3u);
    EXPECT_EQ(t[0].text, "1");
    EXPECT_EQ(t[0].klass, CharClass::Digit);
    EXPECT_EQ(t[1].text, "apple");
    EXPECT_EQ(t[1].klass, CharClass::Latin);
    EXPECT_EQ(t[2].text, "。");
    EXPECT_EQ(t[2].klass, CharClass::Punctuation);
}

// C2 — script-run boundary splits katakana from latin
TEST(TokenizerCharClass, ScriptRunSplit)
{
    MockDict dict({}); // empty → katakana become unknown singletons
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("ネコneko");
    ASSERT_EQ(t.size(), 3u);
    EXPECT_EQ(t[0].text, "ネ");
    EXPECT_EQ(t[1].text, "コ");
    EXPECT_EQ(t[2].text, "neko");
    EXPECT_EQ(t[2].klass, CharClass::Latin);
    EXPECT_FALSE(t[2].known);
}

// K6 — unknown Japanese char + latin run
TEST(TokenizerCharClass, UnknownJapanesePassThrough)
{
    MockDict dict({});
    MaxMatchTokenizer tk(dict);
    auto t = tk.tokenize("猫abc");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].text, "猫");
    EXPECT_FALSE(t[0].known);
    EXPECT_EQ(t[1].text, "abc");
    EXPECT_EQ(t[1].klass, CharClass::Latin);
}
