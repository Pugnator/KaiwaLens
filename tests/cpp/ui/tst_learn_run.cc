/**
 * @file tst_learn_run.cc
 * @brief The daily run deals what it claims: unmet words, resolved, in
 * clusters that fit working memory, anchored in the textbook's order, next
 * to kanji the learner already holds.
 *
 * The shape is the design. If clusters spill past five, or a day on the
 * second week arrives no better connected than day one, or the anchors
 * ignore the book, the run is a shuffled list and the "you hold 学 from
 * 学生" line is decoration.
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

std::vector<const Card *> allCards(const Day &d)
{
    std::vector<const Card *> out;
    for (const auto &c : d.clusters)
    {
        for (const auto &card : c.cards)
        {
            out.push_back(&card);
        }
    }
    for (const auto &card : d.loose)
    {
        out.push_back(&card);
    }
    return out;
}

} // namespace

TEST_F(LearnRun, ADayDealsResolvedUnmetWords)
{
    Day day;
    std::string err;
    std::set<std::string> met = {"学校", "先生"};
    ASSERT_TRUE(dealDay(*search, {5}, met, 30, 7, day, err)) << err;
    EXPECT_GE(day.size(), 27) << "a day may fall a card or two short when a word is not in JMdict, not more";
    EXPECT_LE(day.size(), 30);
    for (const Card *c : allCards(day))
    {
        EXPECT_FALSE(met.count(c->word)) << c->word << " was already met";
        EXPECT_FALSE(c->reading.empty()) << c->word;
        EXPECT_FALSE(c->gloss.empty()) << c->word;
        EXPECT_EQ(c->level, 5);
        // A JLPT row that is two words glued together is not a word.
        EXPECT_EQ(c->word.find(' '), std::string::npos) << c->word;
        for (const auto &g : c->gloss)
        {
            EXPECT_EQ(g.find('('), std::string::npos) << "parentheticals are lexicographer noise: " << g;
        }
    }
}

TEST_F(LearnRun, ASeedDealsTheSameDay)
{
    Day a, b;
    std::string err;
    ASSERT_TRUE(dealDay(*search, {5}, {}, 12, 3, a, err)) << err;
    ASSERT_TRUE(dealDay(*search, {5}, {}, 12, 3, b, err)) << err;
    const auto ca = allCards(a), cb = allCards(b);
    ASSERT_EQ(ca.size(), cb.size());
    for (std::size_t i = 0; i < ca.size(); ++i)
    {
        EXPECT_EQ(ca[i]->word, cb[i]->word);
    }
}

TEST_F(LearnRun, AClusterIsOneKanjiAndFitsInWorkingMemory)
{
    Day day;
    std::string err;
    ASSERT_TRUE(dealDay(*search, {5, 4}, {}, 30, 5, day, err)) << err;
    ASSERT_GE(day.clusters.size(), 5u);
    for (const Cluster &c : day.clusters)
    {
        EXPECT_GE(c.cards.size(), 2u) << c.anchor;
        EXPECT_LE(c.cards.size(), 5u) << c.anchor << " overflows working memory (Johnson: four plus or minus one)";
        EXPECT_FALSE(c.anchorMeanings.empty()) << c.anchor;
        for (const Card &card : c.cards)
        {
            EXPECT_NE(card.word.find(c.anchor), std::string::npos) << card.word << " does not carry " << c.anchor;
        }
    }
    EXPECT_GE(day.loose.size(), 1u) << "kana-only words need a way in";
}

TEST_F(LearnRun, AnchorsFollowTheTextbook)
{
    Day day;
    std::string err;
    ASSERT_TRUE(dealDay(*search, {5}, {}, 30, 1, day, err)) << err;
    ASSERT_GE(day.clusters.size(), 3u);
    // Nothing met, N5 only: the first anchors are the first chart of
    // Nihongo Challenge N5, and they come in the book's order.
    int lastLesson = 0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        const Cluster &c = day.clusters[i];
        EXPECT_GT(c.lesson, 0) << c.anchor << " is not in the textbook";
        EXPECT_EQ(c.textbook, "N5") << c.anchor;
        EXPECT_GE(c.lesson, lastLesson) << c.anchor << " comes before an earlier lesson";
        lastLesson = c.lesson;
    }
    EXPECT_LE(day.clusters.front().lesson, 3) << "the book starts with nature, numbers and position";
}

TEST(LearnAnnotate, TheReminderNamesMetWordsThenFades)
{
    Card card;
    card.word = "\xe5\xad\xa6\xe6\xa0\xa1";                    // 学校
    card.parts = {{"\xe5\xad\xa6", {}}, {"\xe6\xa0\xa1", {}}}; // 学 校

    annotate(card, {"\xe5\xad\xa6\xe7\x94\x9f"}); // 学生
    ASSERT_EQ(card.parts.size(), 2u);
    EXPECT_EQ(card.parts[0].heldCount, 1);
    ASSERT_EQ(card.parts[0].heldIn.size(), 1u);
    EXPECT_EQ(card.parts[0].heldIn.front(), "\xe5\xad\xa6\xe7\x94\x9f");
    EXPECT_FALSE(card.parts[1].held());

    // Norman: knowledge in the world is a reminder; once 学 is held in
    // enough words the examples stop and only "held" remains.
    annotate(card, {"\xe5\xad\xa6\xe7\x94\x9f", "\xe5\xa4\xa7\xe5\xad\xa6", "\xe5\x85\xa5\xe5\xad\xa6",
                    "\xe6\x95\xb0\xe5\xad\xa6"}); // 学生 大学 入学 数学
    EXPECT_EQ(card.parts[0].heldCount, 4);
    EXPECT_TRUE(card.parts[0].heldIn.empty()) << "the reminder should have faded";
    EXPECT_NE(renderEncounter(card).find("held (4 words)"), std::string::npos);

    // The word itself never counts as evidence for its own parts.
    annotate(card, {card.word});
    EXPECT_FALSE(card.parts[0].held());
}

TEST_F(LearnRun, TheSecondLookUsesAnotherSentence)
{
    Day day;
    std::string err;
    ASSERT_TRUE(dealDay(*search, {5}, {}, 30, 2, day, err)) << err;
    int swapped = 0;
    int tried = 0;
    for (const Card *c : allCards(day))
    {
        if (c->sentence.empty())
        {
            continue;
        }
        Card copy = *c;
        ++tried;
        if (otherSentence(*search, copy))
        {
            ++swapped;
            EXPECT_NE(copy.sentence, c->sentence) << c->word;
        }
    }
    ASSERT_GT(tried, 10);
    EXPECT_GT(swapped * 2, tried) << "most N5 words have more than one Tatoeba sentence";
}

TEST_F(LearnRun, LaterDaysArriveBetterConnected)
{
    std::string err;
    const auto stats = simulateDays(*search, {5, 4, 3}, 30, 12, 1, err);
    ASSERT_EQ(stats.size(), 12u) << err;
    const auto ratio = [](const DayStats &d)
    {
        const int kanjiCards = d.cards - d.kanaOnly;
        return kanjiCards ? static_cast<double>(d.withHeldPart) / kanjiCards : 0.0;
    };
    // Inside a cluster every card after the first holds the anchor, so
    // even day one is mostly connected; by the second week the loose and
    // first-of-cluster cards lean on earlier days too.
    EXPECT_GT(ratio(stats.back()), 0.7) << "day 12: " << stats.back().withHeldPart << "/" << stats.back().cards;
    int kana = 0;
    int fromBook = 0;
    int clusters = 0;
    for (const auto &d : stats)
    {
        kana += d.kanaOnly;
        fromBook += d.textbookAnchors;
        clusters += d.clusters;
        EXPECT_GE(d.clusters, 4) << "day " << d.day;
    }
    EXPECT_GT(kana, 0) << "kana-only words are a quarter of N5 and must still be dealt";
    EXPECT_GT(fromBook * 2, clusters) << "most anchors should come from the learner's textbooks";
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
