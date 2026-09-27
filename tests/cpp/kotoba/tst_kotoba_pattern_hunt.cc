/**
 * @file tst_kotoba_pattern_hunt.cc
 * @brief Pattern Hunt needle extraction and round building (#353 phase 2).
 */

#include <nihongo/kotoba_pattern_hunt.hpp>

#include <gtest/gtest.h>

#include <algorithm>

using namespace Kotoba::PatternHunt;

/* ── Needle extraction ── */

TEST(KotobaPatternHunt, NeedleIsTheLiteralBetweenTemplateMarks)
{
    EXPECT_EQ(needleFor("～ので、…"), "ので");
    EXPECT_EQ(needleFor("～のに、…"), "のに");
    EXPECT_EQ(needleFor("～そうです（様態）"), "そうです");
    EXPECT_EQ(needleFor("～ことがあります"), "ことがあります");
}

TEST(KotobaPatternHunt, NeedlePicksTheLongestAlternative)
{
    // ／ separates alternatives; the longest run is the most specific cloze.
    EXPECT_EQ(needleFor("～つもりです／～予定です"), "つもりです");
    EXPECT_EQ(needleFor("～か／～かどうか…"), "かどうか");
}

TEST(KotobaPatternHunt, MetaTitlesAndTinyNeedlesAreUnusable)
{
    // No ～: a chapter title, not a template — no literal presence.
    EXPECT_EQ(needleFor("可能表現(1)"), "");
    EXPECT_EQ(needleFor("尊敬表現"), "");
    EXPECT_EQ(needleFor("復習"), "");
    // Template, but the longest run is a single kana.
    EXPECT_EQ(needleFor("～ば、…(1)"), "");
    EXPECT_EQ(needleFor("お～／ご～"), "");
}

/* ── Round building ── */

namespace
{
std::vector<PatternEntry> bookPool()
{
    // A miniature lesson 21 (contrast set) plus scattered other lessons.
    return {
        {"～ので、…", "ので", 21, 12},          {"～のに、…", "のに", 21, 14},
        {"～なら、…", "なら", 21, 16},          {"～てみます", "てみます", 27, 40},
        {"～ておきます", "ておきます", 27, 44}, {"～らしいです", "らしいです", 33, 70},
    };
}

const std::string kSentence = "雨が降ったので、行きませんでした。";
const std::string kTranslation = "Because it rained, I did not go.";
} // namespace

TEST(KotobaPatternHunt, BuildsAClozeWithTheNeedleBlanked)
{
    const auto pool = bookPool();
    const auto r = buildRound(kSentence, kTranslation, pool[0], pool, 7, 1);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->sentence, kSentence);
    EXPECT_EQ(r->blanked, "雨が降った〔？〕、行きませんでした。");
    EXPECT_EQ(r->translation, kTranslation);
    EXPECT_EQ(r->patternName, "～ので、…");
    EXPECT_EQ(r->lesson, 21);
    EXPECT_EQ(r->page, 12);
    EXPECT_EQ(r->tatoebaId, 7u);
    ASSERT_EQ(r->choices.size(), 4u);
    ASSERT_GE(r->correctIndex, 0);
    EXPECT_EQ(r->choices[static_cast<std::size_t>(r->correctIndex)], "～ので、…");
}

TEST(KotobaPatternHunt, SameLessonPatternsAreThePreferredDistractors)
{
    // Lesson 21 has exactly two other usable patterns; both must be among
    // the distractors — the book's own contrast set outranks the rest.
    const auto pool = bookPool();
    for (uint32_t seed = 0; seed < 20; ++seed)
    {
        const auto r = buildRound(kSentence, kTranslation, pool[0], pool, 1, seed);
        ASSERT_TRUE(r.has_value());
        EXPECT_NE(std::find(r->choices.begin(), r->choices.end(), "～のに、…"), r->choices.end()) << seed;
        EXPECT_NE(std::find(r->choices.begin(), r->choices.end(), "～なら、…"), r->choices.end()) << seed;
    }
}

TEST(KotobaPatternHunt, ANeedlePresentInTheSentenceCannotDistract)
{
    // The sentence contains のに elsewhere: のに as a wrong answer would be
    // defensibly present — fairness excludes it.
    const std::string sentence = "せっかく来たのに、彼は留守だったので、帰りました。";
    const auto pool = bookPool();
    for (uint32_t seed = 0; seed < 20; ++seed)
    {
        const auto r = buildRound(sentence, "t", pool[0], pool, 1, seed);
        ASSERT_TRUE(r.has_value());
        // のに is IN the sentence — it may never appear as a choice.
        EXPECT_EQ(std::find(r->choices.begin(), r->choices.end(), "～のに、…"), r->choices.end()) << seed;
    }
}

TEST(KotobaPatternHunt, RefusesWhenTheNeedleIsAbsentOrChoicesRunOut)
{
    const auto pool = bookPool();
    // Needle not in the sentence.
    EXPECT_FALSE(buildRound("彼は学生です。", "t", pool[0], pool, 1, 1).has_value());
    // Only two potential distractors in the whole pool.
    const std::vector<PatternEntry> tiny = {pool[0], pool[1], pool[2]};
    EXPECT_FALSE(buildRound(kSentence, kTranslation, tiny[0], tiny, 1, 1).has_value());
}

TEST(KotobaPatternHunt, DeterministicUnderSeed)
{
    const auto pool = bookPool();
    const auto a = buildRound(kSentence, kTranslation, pool[0], pool, 1, 9);
    const auto b = buildRound(kSentence, kTranslation, pool[0], pool, 1, 9); //-V656
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_EQ(a->choices, b->choices);
    EXPECT_EQ(a->correctIndex, b->correctIndex);
}

TEST(KotobaPatternHunt, DuplicateNeedlesAcrossLessonsCountOnce)
{
    // なら appears in two lessons (21 and 30 in the real pack): the same
    // needle must not appear twice among the choices.
    auto pool = bookPool();
    pool.push_back({"～なら、…", "なら", 30, 55});
    const auto r = buildRound(kSentence, kTranslation, pool[0], pool, 1, 3);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(std::count(r->choices.begin(), r->choices.end(), "～なら、…"), 1);
}
