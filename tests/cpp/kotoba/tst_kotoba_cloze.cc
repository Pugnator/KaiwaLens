/**
 * @file tst_kotoba_cloze.cc
 * @brief Cloze Review round generation tests (#368).
 *
 * Pure-module tests: a sentence, its tokens and candidates in, a round out,
 * no database. Word selection (the forget queue) and sentence finding are
 * the engine's job; what matters here is that the blank lands on a token
 * boundary and that no distractor is defensible.
 */

#include <nihongo/kotoba_cloze.hpp>
#include <nihongo/kotoba_battle.hpp>
#include "../dict_requirements.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>

using Kotoba::Cloze::buildRound;
using Kotoba::Cloze::Candidate;
using Kotoba::Cloze::glossesOverlap;

namespace
{
Candidate cand(const std::string &surface, const std::string &reading, const std::string &meaning)
{
    return Candidate{surface, reading, meaning};
}

const std::string kSentence = "私は毎朝学校へ行く。";
const std::string kTranslation = "I go to school every morning.";
const std::vector<std::string> kTokens = {"私", "は", "毎朝", "学校", "へ", "行く", "。"};
const Candidate kTarget = cand("学校", "がっこう", "school");

std::vector<Candidate> fairPool()
{
    return {
        cand("病院", "びょういん", "hospital"),
        cand("先生", "せんせい", "teacher; instructor"),
        cand("会社", "かいしゃ", "company; corporation"),
        cand("駅", "えき", "station"),
    };
}
} // namespace

TEST(KotobaCloze, BlanksTheTargetTokenAndBuildsFourChoices)
{
    const auto r = buildRound(kSentence, kTranslation, kTarget, kTokens, fairPool(), 42, 1);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->sentence, kSentence);
    EXPECT_EQ(r->blanked, "私は毎朝〔？〕へ行く。");
    EXPECT_EQ(r->translation, kTranslation);
    EXPECT_EQ(r->tatoebaId, 42u);
    ASSERT_EQ(r->choices.size(), 4u);
    ASSERT_GE(r->correctIndex, 0);
    ASSERT_LT(r->correctIndex, 4);
    EXPECT_EQ(r->choices[static_cast<std::size_t>(r->correctIndex)].surface, "学校");
}

TEST(KotobaCloze, CarriesItsTokensAndTheBlankIndex)
{
    const auto r = buildRound(kSentence, kTranslation, kTarget, kTokens, fairPool(), 1, 1);
    ASSERT_TRUE(r.has_value());
    ASSERT_EQ(r->tokens.size(), kTokens.size());
    std::string rebuilt;
    for (std::size_t i = 0; i < r->tokens.size(); ++i)
    {
        EXPECT_EQ(r->tokens[i].text, kTokens[i]);
        rebuilt += r->tokens[i].text;
    }
    EXPECT_EQ(rebuilt, kSentence);
    ASSERT_GE(r->blankTokenIndex, 0);
    EXPECT_EQ(r->tokens[static_cast<std::size_t>(r->blankTokenIndex)].text, kTarget.surface);
}

TEST(KotobaCloze, TheBlankIsATokenNeverASubstring)
{
    // 車 is inside 電車 but is not a token — blanking mid-word teaches a
    // wrong segmentation, so the round must refuse.
    const auto r = buildRound("電車で行く。", "I go by train.", cand("車", "くるま", "car"),
                              {"電車", "で", "行く", "。"}, fairPool(), 1, 1);
    EXPECT_FALSE(r.has_value());
}

TEST(KotobaCloze, RefusesWhenTokensDoNotRebuildTheSentence)
{
    auto broken = kTokens;
    broken.pop_back(); // concatenation no longer equals the sentence
    const auto r = buildRound(kSentence, kTranslation, kTarget, broken, fairPool(), 1, 1);
    EXPECT_FALSE(r.has_value());
}

TEST(KotobaCloze, RejectsDistractorsPresentInTheSentence)
{
    // 行く appears in the sentence — it cannot compete for the blank.
    auto pool = fairPool();
    pool.insert(pool.begin(), cand("行く", "いく", "to go"));
    for (uint32_t seed = 0; seed < 20; ++seed)
    {
        const auto r = buildRound(kSentence, kTranslation, kTarget, kTokens, pool, 1, seed);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        for (const auto &c : r->choices)
        {
            EXPECT_NE(c.surface, "行く") << "seed " << seed;
        }
    }
}

TEST(KotobaCloze, RejectsSynonymDistractors)
{
    // 学院 shares the gloss "school" — it would fill the same blank.
    auto pool = fairPool();
    pool.insert(pool.begin(), cand("学院", "がくいん", "school; academy"));
    for (uint32_t seed = 0; seed < 20; ++seed)
    {
        const auto r = buildRound(kSentence, kTranslation, kTarget, kTokens, pool, 1, seed);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        for (const auto &c : r->choices)
        {
            EXPECT_NE(c.surface, "学院") << "seed " << seed;
        }
    }
}

TEST(KotobaCloze, RefusesWhenFewerThanThreeFairDistractorsRemain)
{
    const std::vector<Candidate> tooFew = {
        cand("学院", "がくいん", "school; academy"), // synonym — out
        cand("行く", "いく", "to go"),               // in the sentence — out
        cand("病院", "びょういん", "hospital"),
        cand("駅", "えき", "station"),
    };
    const auto r = buildRound(kSentence, kTranslation, kTarget, kTokens, tooFew, 1, 1);
    EXPECT_FALSE(r.has_value());
}

TEST(KotobaCloze, ChoicesAreDistinctAndTheAnswerAppearsOnce)
{
    auto pool = fairPool();
    pool.push_back(cand("病院", "びょういん", "hospital")); // duplicate supply
    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        const auto r = buildRound(kSentence, kTranslation, kTarget, kTokens, pool, 1, seed);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        std::set<std::string> distinct;
        for (const auto &c : r->choices)
        {
            EXPECT_TRUE(distinct.insert(c.surface).second) << "duplicate at seed " << seed;
        }
        EXPECT_EQ(
            std::count_if(r->choices.begin(), r->choices.end(), [](const Candidate &c) { return c.surface == "学校"; }),
            1)
            << "seed " << seed;
    }
}

TEST(KotobaCloze, DeterministicUnderASeed)
{
    const auto a = buildRound(kSentence, kTranslation, kTarget, kTokens, fairPool(), 1, 7);
    const auto b = buildRound(kSentence, kTranslation, kTarget, kTokens, fairPool(), 1, 7); //-V656
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_EQ(a->correctIndex, b->correctIndex);
    for (std::size_t i = 0; i < a->choices.size(); ++i)
    {
        EXPECT_EQ(a->choices[i].surface, b->choices[i].surface);
    }
}

/**
 * Spec 021 US3: preferSimilar puts the target's lookalikes first and leaves
 * the rest in the order given. 小学校 shares two kanji with 学校 and its whole
 * tail (0.55); 高校 one kanji and the last two mora (0.35); 机 and 風邪 share
 * nothing and stay where they were. Fails without the function.
 */
TEST(KotobaCloze, PreferSimilarPutsLookalikesFirst)
{
    const Candidate target = cand("学校", "がっこう", "school");
    const auto ordered = Kotoba::Cloze::preferSimilar(
        target, {cand("机", "つくえ", "desk"), cand("高校", "こうこう", "high school"), cand("風邪", "かぜ", "cold"),
                 cand("小学校", "しょうがっこう", "elementary school")});
    ASSERT_EQ(ordered.size(), 4u);
    EXPECT_EQ(ordered[0].surface, "小学校");
    EXPECT_EQ(ordered[1].surface, "高校");
    EXPECT_EQ(ordered[2].surface, "机");
    EXPECT_EQ(ordered[3].surface, "風邪");
}

TEST(KotobaCloze, GlossOverlapIsPhraseExactAndCaseInsensitive)
{
    EXPECT_TRUE(glossesOverlap("school", "school; academy"));
    EXPECT_TRUE(glossesOverlap("School", "academy, school"));
    EXPECT_FALSE(glossesOverlap("to hear; to listen", "to be effective"));
    // Phrase-exact: "school" the word is not "school of fish" the phrase.
    EXPECT_FALSE(glossesOverlap("school", "school of fish"));
    EXPECT_FALSE(glossesOverlap("", "school"));
}

/* ── The whole chain, against the real corpus ── */

TEST(KotobaClozeCorpus, StartsARoundFromTheRealCorpus)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Jlpt, KaiwaTest::Dict::Tatoeba);

    // The engine half cannot be unit-tested with synthetic data: whether a
    // pool word actually survives sentence finding, tokenizing, and the
    // fairness gates is a question about real data. With an empty lookup
    // log this exercises the pool-fallback path — the mode must have rounds
    // before the log has history.
    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));
    game.setWordSource(Kotoba::WordSource::Dictionary);
    game.setJlptFilter("N5");

    ASSERT_TRUE(game.startRound(Kotoba::GameMode::Cloze)) << game.getLastError();
    EXPECT_TRUE(game.isClozeMode());

    // A blanked sentence, its translation, four distinct choices, one right.
    const std::string &blanked = game.getClozeBlanked();
    EXPECT_NE(blanked.find("\xE3\x80\x94\xEF\xBC\x9F\xE3\x80\x95"), std::string::npos) << blanked; // 〔？〕
    EXPECT_FALSE(game.getClozeTranslation().empty());
    const auto choices = game.getClozeChoices();
    ASSERT_EQ(choices.size(), 4u);
    std::set<std::string> distinct(choices.begin(), choices.end());
    EXPECT_EQ(distinct.size(), 4u);
    const int correct = game.getClozeCorrectIndex();
    ASSERT_GE(correct, 0);
    ASSERT_LT(correct, 4);

    // The answer restores the sentence: it must not still contain the blank
    // and must contain the winning word.
    const std::string &sentence = game.getClozeSentence();
    EXPECT_EQ(sentence.find("\xE3\x80\x94\xEF\xBC\x9F\xE3\x80\x95"), std::string::npos);
    EXPECT_NE(sentence.find(choices[static_cast<std::size_t>(correct)]), std::string::npos);
    EXPECT_FALSE(game.getClozeWordMeaning().empty());

    // The hoverable sentence view (#368 feedback): tokens rebuild the
    // sentence, the blank index points at the winning word, and the
    // tokenizer's dictionary matches gave at least one surrounding token a
    // meaning to show.
    const auto tokens = game.getClozeSentenceTokens();
    ASSERT_FALSE(tokens.empty());
    std::string rebuilt;
    for (const auto &t : tokens)
    {
        rebuilt += t.text;
    }
    EXPECT_EQ(rebuilt, sentence);
    const int blank = game.getClozeBlankIndex();
    ASSERT_GE(blank, 0);
    ASSERT_LT(blank, static_cast<int>(tokens.size()));
    EXPECT_EQ(tokens[static_cast<std::size_t>(blank)].text, choices[static_cast<std::size_t>(correct)]);
    EXPECT_TRUE(std::any_of(tokens.begin(), tokens.end(), [&](const Kotoba::KotobaBattle::ClozeSentenceToken &t)
                            { return t.text != tokens[static_cast<std::size_t>(blank)].text && !t.meaning.empty(); }))
        << "no surrounding token carries hover info in: " << sentence;

    // Rounds keep coming.
    for (int i = 0; i < 3; ++i)
    {
        EXPECT_TRUE(game.startRound(Kotoba::GameMode::Cloze)) << game.getLastError();
    }
}
