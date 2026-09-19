/**
 * @file tst_learn_run.cc
 * @brief The daily run deals what it claims: unmet words, resolved, ordered
 * next to kanji the learner already holds.
 *
 * The ordering is the design. If a batch on day ten arrives no better
 * connected than a batch on day one, the run is a shuffled list and the
 * "you hold 学 from 学生" line is decoration.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hpp"
#include "nihongo/learn_run.hpp"

#include <dict_search.hpp>

#include <filesystem>

namespace
{

using namespace Kotoba::Learn;

class LearnRun : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
        search = std::make_unique<Search::DictSearch>();
        ASSERT_TRUE(search->jlpt) << "JLPT lists are part of the corpus";
    }

    std::unique_ptr<Search::DictSearch> search;
};

} // namespace

TEST_F(LearnRun, ADayDealsResolvedUnmetWords)
{
    std::vector<Card> batch;
    std::string err;
    std::set<std::string> met = {"学校", "先生"};
    ASSERT_TRUE(dealBatch(*search, {5}, met, 30, 7, batch, err)) << err;
    EXPECT_EQ(batch.size(), 30u);
    for (const Card &c : batch)
    {
        EXPECT_FALSE(met.count(c.word)) << c.word << " was already met";
        EXPECT_FALSE(c.reading.empty()) << c.word;
        EXPECT_FALSE(c.gloss.empty()) << c.word;
        EXPECT_EQ(c.level, 5);
        // A JLPT row that is two words glued together is not a word.
        EXPECT_EQ(c.word.find(' '), std::string::npos) << c.word;
    }
}

TEST_F(LearnRun, ASeedDealsTheSameDay)
{
    std::vector<Card> a, b;
    std::string err;
    ASSERT_TRUE(dealBatch(*search, {5}, {}, 12, 3, a, err)) << err;
    ASSERT_TRUE(dealBatch(*search, {5}, {}, 12, 3, b, err)) << err;
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        EXPECT_EQ(a[i].word, b[i].word);
    }
}

TEST_F(LearnRun, TheHeldPartsAreTheOnesTheLearnerMet)
{
    std::vector<Card> batch;
    std::string err;
    // 学 is held; 校 is not. Whatever 学-word is dealt must say so.
    std::set<std::string> met = {"学生"};
    ASSERT_TRUE(dealBatch(*search, {5, 4}, met, 30, 5, batch, err)) << err;
    bool sawHeldGaku = false;
    for (const Card &c : batch)
    {
        for (const Part &p : c.parts)
        {
            if (p.kanji == "\xe5\xad\xa6") // 学
            {
                sawHeldGaku = true;
                EXPECT_TRUE(p.known()) << c.word;
                ASSERT_FALSE(p.knownIn.empty());
                EXPECT_EQ(p.knownIn.front(), "\xe5\xad\xa6\xe7\x94\x9f"); // 学生
            }
        }
    }
    EXPECT_TRUE(sawHeldGaku) << "greedy overlap should have dealt a 学 word first";
}

TEST_F(LearnRun, LaterDaysArriveBetterConnected)
{
    std::string err;
    const auto stats = simulateDays(*search, {5, 4, 3}, 30, 12, 1, err);
    ASSERT_EQ(stats.size(), 12u) << err;
    const auto ratio = [](const DayStats &d)
    {
        const int kanjiCards = d.cards - d.kanaOnly;
        return kanjiCards ? static_cast<double>(d.withKnownPart) / kanjiCards : 0.0;
    };
    // Day one has nothing to lean on but itself; by the second week the
    // batch should be mostly next-door to something held.
    EXPECT_GT(ratio(stats.back()), 0.6) << "day 12: " << stats.back().withKnownPart << "/" << stats.back().cards;
    EXPECT_GT(ratio(stats.back()), ratio(stats.front()));
    // Kana-only words are a quarter of N5 and must still be dealt.
    int kana = 0;
    for (const auto &d : stats)
    {
        kana += d.kanaOnly;
    }
    EXPECT_GT(kana, 0);
}

TEST(LearnGuess, AGuessLandsOnMeaningNotSpelling)
{
    const std::vector<std::string> school = {"school", "educational institution"};
    EXPECT_TRUE(guessMatches("school", school));
    EXPECT_TRUE(guessMatches("a School", school));
    EXPECT_TRUE(guessMatches("schools", school));
    EXPECT_TRUE(guessMatches("some kind of institution", school));
    EXPECT_FALSE(guessMatches("cat", school));
    EXPECT_FALSE(guessMatches("", school));
    EXPECT_FALSE(guessMatches("the", school));

    const std::vector<std::string> up = {"above", "up", "over"};
    EXPECT_TRUE(guessMatches("up", up)) << "two-letter meanings are meanings";
    EXPECT_TRUE(guessMatches("to go", {"to go"})) << "a gloss that is all stop words still matches whole";
}

TEST(LearnProgress, TheMetListRoundTrips)
{
    const auto path = (std::filesystem::temp_directory_path() / "kaiwa_learn_met_test.txt").string();
    std::set<std::string> met = {"\xe5\xad\xa6\xe6\xa0\xa1", "\xe3\x81\x82\xe3\x81\xb3\xe3\x82\x8b"}; // 学校 あびる
    ASSERT_TRUE(saveMet(path, met));
    std::set<std::string> back;
    ASSERT_TRUE(loadMet(path, back));
    EXPECT_EQ(back, met);
    std::filesystem::remove(path);
    std::set<std::string> none;
    EXPECT_FALSE(loadMet(path, none)) << "a missing file is not an error, just nothing met";
    EXPECT_TRUE(none.empty());
}
