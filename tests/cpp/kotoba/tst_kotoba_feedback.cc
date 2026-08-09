/**
 * @file tst_kotoba_feedback.cc
 * @brief Unit tests for Kotoba::computeFeedback() — Wordle-style kana feedback.
 *
 * T058: Tests exact match, partial match, no match, duplicate characters,
 *       mixed kana lengths, katakana input, and empty input.
 */

#include <gtest/gtest.h>
#include "nihongo/kotoba_feedback.hpp"

using Kotoba::CharFeedback;
using Kotoba::computeFeedback;

class KotobaFeedbackTest : public ::testing::Test
{
};

// ═══════════════════════ Exact Match (All Green) ═════════════════════════

TEST_F(KotobaFeedbackTest, ExactMatch_AllCorrect)
{
    // guess == target → every char green
    auto fb = computeFeedback("さくら", "さくら");
    ASSERT_EQ(fb.size(), 3u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);
    EXPECT_EQ(fb[1], CharFeedback::Correct);
    EXPECT_EQ(fb[2], CharFeedback::Correct);
}

TEST_F(KotobaFeedbackTest, ExactMatch_TwoChars)
{
    auto fb = computeFeedback("ほん", "ほん");
    ASSERT_EQ(fb.size(), 2u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);
    EXPECT_EQ(fb[1], CharFeedback::Correct);
}

// ════════════════════ Partial Match (Yellow / WrongPosition) ═════════════

TEST_F(KotobaFeedbackTest, PartialMatch_WrongPositions)
{
    // guess="くさら" target="さくら": く→yellow(pos0 vs pos1), さ→yellow(pos1 vs pos0), ら→green
    auto fb = computeFeedback("くさら", "さくら");
    ASSERT_EQ(fb.size(), 3u);
    EXPECT_EQ(fb[0], CharFeedback::WrongPosition); // く is at pos 1 in target
    EXPECT_EQ(fb[1], CharFeedback::WrongPosition); // さ is at pos 0 in target
    EXPECT_EQ(fb[2], CharFeedback::Correct);       // ら matches pos 2
}

TEST_F(KotobaFeedbackTest, PartialMatch_OneCorrectOneWrong)
{
    // guess="さらく" target="さくら": さ→green, ら→yellow, く→yellow
    auto fb = computeFeedback("さらく", "さくら");
    ASSERT_EQ(fb.size(), 3u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);       // さ exact
    EXPECT_EQ(fb[1], CharFeedback::WrongPosition); // ら is in target but pos 2
    EXPECT_EQ(fb[2], CharFeedback::WrongPosition); // く is in target but pos 1
}

// ═══════════════════════ No Match (All Grey) ═════════════════════════════

TEST_F(KotobaFeedbackTest, NoMatch_AllNotInWord)
{
    // guess="たちつ" target="さくら": no overlap
    auto fb = computeFeedback("たちつ", "さくら");
    ASSERT_EQ(fb.size(), 3u);
    EXPECT_EQ(fb[0], CharFeedback::NotInWord);
    EXPECT_EQ(fb[1], CharFeedback::NotInWord);
    EXPECT_EQ(fb[2], CharFeedback::NotInWord);
}

// ══════════════════════ Duplicate Characters ═════════════════════════════

TEST_F(KotobaFeedbackTest, DuplicateGuessChars_OnlyOneYellow)
{
    // guess="ささら" target="さくら": first さ→green(pos0), second さ→grey(already consumed), ら→green
    auto fb = computeFeedback("ささら", "さくら");
    ASSERT_EQ(fb.size(), 3u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);   // さ exact match at 0
    EXPECT_EQ(fb[1], CharFeedback::NotInWord); // second さ — target's さ already used
    EXPECT_EQ(fb[2], CharFeedback::Correct);   // ら exact match at 2
}

TEST_F(KotobaFeedbackTest, DuplicateInTarget_TwoMatches)
{
    // target has duplicate: "ここ" (ko ko). guess="こき": first こ→green, き→grey
    auto fb = computeFeedback("こき", "ここ");
    ASSERT_EQ(fb.size(), 2u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);   // こ exact at 0
    EXPECT_EQ(fb[1], CharFeedback::NotInWord); // き not in target
}

TEST_F(KotobaFeedbackTest, DuplicateInTarget_SecondYellow)
{
    // target="ここ", guess="きこ": き→grey, こ→green (exact match at pos 1)
    auto fb = computeFeedback("きこ", "ここ");
    ASSERT_EQ(fb.size(), 2u);
    EXPECT_EQ(fb[0], CharFeedback::NotInWord); // き not in target
    EXPECT_EQ(fb[1], CharFeedback::Correct);   // こ exact match at pos 1
}

TEST_F(KotobaFeedbackTest, DuplicateBothInGuessAndTarget)
{
    // target="ここ", guess="ここ": both green
    auto fb = computeFeedback("ここ", "ここ");
    ASSERT_EQ(fb.size(), 2u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);
    EXPECT_EQ(fb[1], CharFeedback::Correct);
}

// ══════════════════════ Mixed Kana Lengths ════════════════════════════════

TEST_F(KotobaFeedbackTest, LongerGuess_ExtraCharsGrey)
{
    // guess is longer than target — extra chars should be NotInWord
    auto fb = computeFeedback("さくらん", "さくら");
    ASSERT_EQ(fb.size(), 4u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);
    EXPECT_EQ(fb[1], CharFeedback::Correct);
    EXPECT_EQ(fb[2], CharFeedback::Correct);
    EXPECT_EQ(fb[3], CharFeedback::NotInWord); // ん beyond target length
}

TEST_F(KotobaFeedbackTest, FourCharWord)
{
    // "しんぶん" exact match
    auto fb = computeFeedback("しんぶん", "しんぶん");
    ASSERT_EQ(fb.size(), 4u);
    for (auto f : fb)
    {
        EXPECT_EQ(f, CharFeedback::Correct);
    }
}

// ════════════════════════ Katakana Input ══════════════════════════════════

TEST_F(KotobaFeedbackTest, KatakanaGuessVsKatakanaTarget)
{
    // Pure katakana comparison — codepoints should match
    auto fb = computeFeedback("サクラ", "サクラ");
    ASSERT_EQ(fb.size(), 3u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);
    EXPECT_EQ(fb[1], CharFeedback::Correct);
    EXPECT_EQ(fb[2], CharFeedback::Correct);
}

TEST_F(KotobaFeedbackTest, KatakanaVsHiragana_NoMatch)
{
    // Katakana vs hiragana are different codepoints — no match
    // サ (U+30B5) vs さ (U+3055) — different
    auto fb = computeFeedback("サクラ", "さくら");
    ASSERT_EQ(fb.size(), 3u);
    EXPECT_EQ(fb[0], CharFeedback::NotInWord);
    EXPECT_EQ(fb[1], CharFeedback::NotInWord);
    EXPECT_EQ(fb[2], CharFeedback::NotInWord);
}

// ══════════════════════════ Empty Input ═══════════════════════════════════

TEST_F(KotobaFeedbackTest, EmptyGuess_ReturnsEmpty)
{
    auto fb = computeFeedback("", "さくら");
    EXPECT_TRUE(fb.empty());
}

TEST_F(KotobaFeedbackTest, BothEmpty_ReturnsEmpty)
{
    auto fb = computeFeedback("", "");
    EXPECT_TRUE(fb.empty());
}

// ══════════════════════ Single Character ══════════════════════════════════

TEST_F(KotobaFeedbackTest, SingleChar_Correct)
{
    auto fb = computeFeedback("あ", "あ");
    ASSERT_EQ(fb.size(), 1u);
    EXPECT_EQ(fb[0], CharFeedback::Correct);
}

TEST_F(KotobaFeedbackTest, SingleChar_NotInWord)
{
    auto fb = computeFeedback("あ", "い");
    ASSERT_EQ(fb.size(), 1u);
    EXPECT_EQ(fb[0], CharFeedback::NotInWord);
}
