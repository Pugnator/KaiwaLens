/**
 * @file tst_kotoba_gairaigo.cc
 * @brief 外来語 → 和語 round generation tests (#364).
 *
 * Pure-module tests: pool entries in, rounds out, no database. The pairing
 * itself (the gloss-overlap join) is the engine's job and is exercised by
 * building the real pool; what matters here is that a round is fair.
 */

#include <nihongo/kotoba_gairaigo.hpp>
#include <nihongo/kotoba_battle.hpp>
#include "../dict_requirements.hpp"
#include <nihongo/unicode_convert.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <set>

using Kotoba::Gairaigo::generateRound;
using Kotoba::Gairaigo::PoolEntry;

namespace
{
PoolEntry entry(const std::string &kata, const std::string &native, const std::string &reading,
                std::vector<std::string> glosses, const std::string &lang = "", bool wasei = false)
{
    PoolEntry e;
    e.katakana = kata;
    e.native = native;
    e.nativeReading = reading;
    e.sharedGlosses = std::move(glosses);
    e.sourceLanguage = lang;
    e.wasei = wasei;
    return e;
}

std::vector<PoolEntry> samplePool()
{
    return {
        entry("デスク", "机", "つくえ", {"desk"}),
        entry("インフルエンザ", "風邪", "かぜ", {"flu", "influenza"}),
        entry("アトリエ", "工房", "こうぼう", {"atelier", "studio", "workshop"}, "fre"),
        entry("アルバイト", "内職", "ないしょく", {"part-time job", "side job"}, "ger"),
        entry("エアメール", "航空便", "こうくうびん", {"air mail", "airmail"}),
        entry("ナイター", "夜間試合", "やかんじあい", {"night game"}, "", true),
    };
}

/// The native word as the resemblance ranking sees it (spec 021 US3).
PoolEntry withFeatures(PoolEntry e)
{
    e.nativeFeatures.kanji = Nihongo::kanjiOf(e.native);
    e.nativeFeatures.reading = e.nativeReading;
    e.nativeFeatures.kinds.set(Nihongo::KindNoun);
    return e;
}
} // namespace

TEST(KotobaGairaigo, BuildsAFourChoiceRound)
{
    const auto r = generateRound(samplePool(), 1);
    ASSERT_TRUE(r.has_value());
    EXPECT_FALSE(r->prompt.empty());
    ASSERT_EQ(r->choices.size(), 4u);
    ASSERT_GE(r->correctIndex, 0);
    EXPECT_LT(r->correctIndex, 4);
    EXPECT_FALSE(r->gloss.empty());
}

TEST(KotobaGairaigo, TheAnswerAppearsExactlyOnceAndChoicesAreDistinct)
{
    for (uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto r = generateRound(samplePool(), seed);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;

        std::set<std::string> distinct;
        for (const auto &c : r->choices)
        {
            EXPECT_TRUE(distinct.insert(c.native).second) << "duplicate choice at seed " << seed;
        }
        const auto &answer = r->choices[static_cast<std::size_t>(r->correctIndex)];
        EXPECT_EQ(std::count_if(r->choices.begin(), r->choices.end(),
                                [&](const Kotoba::Gairaigo::Choice &c) { return c.native == answer.native; }),
                  1)
            << "seed " << seed;
    }
}

TEST(KotobaGairaigo, NoDistractorIsDefensibleForThePrompt)
{
    // アニメ and アニメーション both mean "animation", so 漫画映画 must never
    // be offered against the prompt アニメ — that round would have two
    // correct answers. Note the rule is about the PROMPT, not about the
    // choices resembling one another: 動画 and 漫画映画 may share a round
    // happily when the prompt is デスク, since neither is then defensible.
    const std::vector<PoolEntry> pool = {
        entry("アニメ", "動画", "どうが", {"animation", "animated cartoon"}),
        entry("アニメーション", "漫画映画", "まんがえいが", {"animation", "animated cartoon"}),
        entry("デスク", "机", "つくえ", {"desk"}),
        entry("エアメール", "航空便", "こうくうびん", {"air mail"}),
        entry("アトリエ", "工房", "こうぼう", {"studio"}),
    };

    const auto glossesOf = [&pool](const std::string &native) -> std::vector<std::string>
    {
        for (const auto &e : pool)
        {
            if (e.native == native)
            {
                return e.sharedGlosses;
            }
        }
        return {};
    };

    for (uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto r = generateRound(pool, seed);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;

        const auto answer = r->choices[static_cast<std::size_t>(r->correctIndex)].native;
        const auto answerGlosses = glossesOf(answer);
        for (std::size_t i = 0; i < r->choices.size(); ++i)
        {
            if (static_cast<int>(i) == r->correctIndex)
            {
                continue;
            }
            for (const auto &g : glossesOf(r->choices[i].native))
            {
                EXPECT_EQ(std::find(answerGlosses.begin(), answerGlosses.end(), g), answerGlosses.end())
                    << "'" << r->choices[i].native << "' also means '" << g << "' for prompt " << r->prompt
                    << " at seed " << seed;
            }
        }
    }
}

TEST(KotobaGairaigo, CarriesEtymologyThroughToTheRound)
{
    // The source language and the wasei flag are the result screen's reward
    // for finishing; losing them in the round would make that screen lie.
    bool sawFrench = false;
    bool sawWasei = false;
    for (uint32_t seed = 0; seed < 200 && !(sawFrench && sawWasei); ++seed)
    {
        const auto r = generateRound(samplePool(), seed);
        ASSERT_TRUE(r.has_value());
        if (r->prompt == "アトリエ")
        {
            EXPECT_EQ(r->sourceLanguage, "fre");
            sawFrench = true;
        }
        if (r->prompt == "ナイター")
        {
            EXPECT_TRUE(r->wasei);
            sawWasei = true;
        }
    }
    EXPECT_TRUE(sawFrench);
    EXPECT_TRUE(sawWasei);
}

TEST(KotobaGairaigo, DeterministicUnderSeed)
{
    const auto a = generateRound(samplePool(), 7);
    const auto b = generateRound(samplePool(), 7); //-V656
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_EQ(a->prompt, b->prompt);
    EXPECT_EQ(a->correctIndex, b->correctIndex);
    ASSERT_EQ(a->choices.size(), b->choices.size());
    for (std::size_t i = 0; i < a->choices.size(); ++i)
    {
        EXPECT_EQ(a->choices[i].native, b->choices[i].native);
    }
}

/**
 * Spec 021 US3: wrong answers that RESEMBLE the right one come first. The
 * answer for スクール is 学校; 小学校 shares two of its kanji and its whole
 * tail, 高校 one kanji and the last two mora, while 机, 風邪, 工房 and 航空便
 * share nothing. With features on the pool both lookalikes must be offered
 * every time; without the ranking the shuffled pool offers them by luck,
 * which is what this test fails on.
 */
TEST(KotobaGairaigo, OffersLookalikesOfTheAnswerFirst)
{
    const std::vector<PoolEntry> pool = {
        withFeatures(entry("スクール", "学校", "がっこう", {"school"})),
        withFeatures(entry("エレメンタリー", "小学校", "しょうがっこう", {"elementary school"})),
        withFeatures(entry("ハイスクール", "高校", "こうこう", {"high school"})),
        withFeatures(entry("デスク", "机", "つくえ", {"desk"})),
        withFeatures(entry("インフルエンザ", "風邪", "かぜ", {"flu"})),
        withFeatures(entry("アトリエ", "工房", "こうぼう", {"studio"})),
        withFeatures(entry("エアメール", "航空便", "こうくうびん", {"air mail"})),
    };
    int seen = 0;
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const auto r = generateRound(pool, seed);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        if (r->prompt != "スクール")
        {
            continue;
        }
        ++seen;
        const auto offers = [&](const char *native)
        {
            return std::any_of(r->choices.begin(), r->choices.end(),
                               [&](const Kotoba::Gairaigo::Choice &c) { return c.native == native; });
        };
        EXPECT_TRUE(offers("小学校")) << "seed " << seed;
        EXPECT_TRUE(offers("高校")) << "seed " << seed;
    }
    EXPECT_GT(seen, 0) << "200 seeds never dealt the スクール round";
}

TEST(KotobaGairaigo, RefusesWhenThePoolCannotFillFourFairSlots)
{
    EXPECT_FALSE(generateRound({}, 1).has_value());
    EXPECT_FALSE(generateRound({entry("デスク", "机", "つくえ", {"desk"})}, 1).has_value());

    // Four entries, but every one shares a sense with every other: no round
    // can be built without two defensible answers.
    const std::vector<PoolEntry> allAlike = {
        entry("ア", "一", "いち", {"same"}),
        entry("イ", "二", "に", {"same"}),
        entry("ウ", "三", "さん", {"same"}),
        entry("エ", "四", "よん", {"same"}),
    };
    EXPECT_FALSE(generateRound(allAlike, 1).has_value());
}

/* ── The pairing itself, against the real corpus ── */

TEST(KotobaGairaigoCorpus, PoolPairsLoanwordsWithNativeWords)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);

    // The pool builder is the half that cannot be unit-tested with
    // synthetic data: it is a gloss-overlap join over JMdict, and the whole
    // question is whether real data survives it. Starting a round exercises
    // the build end to end.
    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));

    ASSERT_TRUE(game.startRound(Kotoba::GameMode::Gairaigo)) << game.getLastError();
    EXPECT_TRUE(game.isGairaigoMode());

    // A katakana prompt, four distinct native answers, one of them right.
    EXPECT_FALSE(game.getGairaigoPrompt().empty());
    const auto choices = game.getGairaigoChoices();
    ASSERT_EQ(choices.size(), 4u);
    for (const auto &c : choices)
    {
        EXPECT_FALSE(c.empty());
    }
    const int correct = game.getGairaigoCorrectIndex();
    ASSERT_GE(correct, 0);
    ASSERT_LT(correct, 4);
    EXPECT_FALSE(game.getGairaigoGloss().empty());

    // Rounds keep coming from the same pool.
    for (int i = 0; i < 5; ++i)
    {
        EXPECT_TRUE(game.startRound(Kotoba::GameMode::Gairaigo)) << game.getLastError();
    }
}

/**
 * The answer to "say it in Japanese" must not be a loanword itself, and
 * the clue must be the loanword's CENTRAL sense.
 *
 * Field report: ミルク was clued "baby milk" and answered 粉ミルク - the
 * prompt inside its own answer. Three defects met there: JMdict's sense
 * order was lost to a std::set (so "baby milk" sorted before "milk"),
 * gloss-overlap counting rewarded agreement on narrow senses (人工乳
 * shares two, 乳 shares one), and nothing forbade a katakana-bearing
 * answer. 8.7% of JMdict kanji forms contain katakana, so that last one
 * was a wide net rather than one odd entry.
 */
TEST(KotobaGairaigoCorpus, TheAnswerIsNeverItselfALoanword)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);

    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));

    const auto hasKatakana = [](const std::string &s)
    {
        const auto cps = UnicodeConvert::detail::utf8ToUtf32(s);
        return std::any_of(cps.begin(), cps.end(), [](char32_t c) { return (c >= 0x30A0 && c <= 0x30FF); });
    };

    // Sample widely: the pool is large and the bad pairs were a minority.
    for (int round = 0; round < 40; ++round)
    {
        ASSERT_TRUE(game.startRound(Kotoba::GameMode::Gairaigo)) << game.getLastError();
        const auto prompt = game.getGairaigoPrompt();
        const auto choices = game.getGairaigoChoices();
        const int correct = game.getGairaigoCorrectIndex();
        ASSERT_GE(correct, 0);
        ASSERT_LT(correct, static_cast<int>(choices.size()));

        for (const auto &choice : choices)
        {
            EXPECT_FALSE(hasKatakana(choice)) << "prompt " << prompt << " offers a katakana answer: " << choice;
        }
        EXPECT_EQ(choices[static_cast<std::size_t>(correct)].find(prompt), std::string::npos)
            << "the prompt is inside its own answer: " << prompt << " -> "
            << choices[static_cast<std::size_t>(correct)];
    }
}
