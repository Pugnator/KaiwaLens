/**
 * @file tst_word_performance.cc
 * @brief The performance table: its key, its limits, and its schedule.
 *
 * Three separate things went wrong here and none of them could be seen from
 * the screen, which is why they lasted:
 *
 *  - getWeightedWords(0) meant "no limit" to every caller and "return no
 *    rows" to SQLite. The adaptive draw therefore ran on an empty table for
 *    its entire life, scoring every word as never-seen. A game whose word
 *    choice is random-looking by design cannot show that it has stopped
 *    adapting, and no test asked.
 *  - The table was keyed on the reading, so 急 and 球 shared one row
 *    (docs/REPETITION-DESIGN.md §3.1).
 *  - The weight restarted from 1.0 every round instead of accumulating (§3.2).
 *
 * LimitZeroMeansEveryRow is the load-bearing test in this file. The rest
 * would still have passed while the feature did nothing.
 *
 * Uses a temporary database file, like tst_review_store.cc, so the migration
 * path is exercised rather than bypassed.
 */
#include <gtest/gtest.h>

#include "nihongo/kotoba_store.hpp"

#include <SQLiteCpp/SQLiteCpp.h>

#include <ctime>
#include <filesystem>
#include <random>
#include <string>

namespace
{
using Kotoba::KotobaStore;
using Kotoba::WordPerformance;

class WordPerformanceTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        path_ = std::filesystem::temp_directory_path() /
                ("kaiwa-wordperf-test-" + std::to_string(std::random_device{}()) + ".db3");
        store_ = std::make_unique<KotobaStore>(path_.string());
        ASSERT_TRUE(store_->migrate()) << "migration failed";
    }

    void TearDown() override
    {
        store_.reset();
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    std::filesystem::path path_;
    std::unique_ptr<KotobaStore> store_;
};

TEST_F(WordPerformanceTest, LimitZeroMeansEveryRow)
{
    // The regression test for the bug that made the whole adaptive draw inert.
    // SQLite reads a literal LIMIT 0 as "no rows"; every caller in the game
    // passed 0 meaning "no limit".
    for (std::uint32_t i = 1; i <= 5; ++i)
    {
        ASSERT_TRUE(store_->upsertWordPerformance(i, "reading" + std::to_string(i), "surface", 1, 0, 1.0f, 1.0f));
    }

    EXPECT_EQ(store_->getWeightedWords(0).size(), 5u) << "0 must mean every row, not none";
    EXPECT_EQ(store_->getWeightedWords(-1).size(), 5u) << "a negative limit is SQLite's own spelling of no limit";
    EXPECT_EQ(store_->getWeightedWords(3).size(), 3u) << "a positive limit still limits";
}

TEST_F(WordPerformanceTest, CountMatchesTheTable)
{
    EXPECT_EQ(store_->wordPerformanceCount(), 0);
    for (std::uint32_t i = 1; i <= 4; ++i)
    {
        store_->upsertWordPerformance(i, "reading" + std::to_string(i), "surface", 1, 0, 1.0f, 1.0f);
    }
    EXPECT_EQ(store_->wordPerformanceCount(), 4);

    // Same word again is not a new word - this is what the Century Club badge
    // and the coverage percentage both actually mean.
    store_->upsertWordPerformance(1, "reading1", "surface", 1, 0, 1.0f, 1.0f);
    EXPECT_EQ(store_->wordPerformanceCount(), 4);
}

TEST_F(WordPerformanceTest, HomophonesKeepSeparateHistories)
{
    // §3.1, the whole point. きゅう is 急, 球, 給, 旧 and 九; answering one of
    // them must not mark the rest as practised.
    store_->upsertWordPerformance(1001, "きゅう", "急", 1, 0, 1.0f, 1.0f);
    store_->upsertWordPerformance(1002, "きゅう", "球", 0, 1, 3.0f, 2.0f);

    EXPECT_EQ(store_->wordPerformanceCount(), 2) << "one row per word, not one per reading";

    const auto hurry = store_->getWordPerformance(1001, "きゅう");
    const auto ball = store_->getWordPerformance(1002, "きゅう");

    EXPECT_EQ(hurry.surface, "急");
    EXPECT_EQ(hurry.timesCorrect, 1);
    EXPECT_EQ(hurry.timesFailed, 0);

    EXPECT_EQ(ball.surface, "球");
    EXPECT_EQ(ball.timesCorrect, 0);
    EXPECT_EQ(ball.timesFailed, 1);
}

TEST_F(WordPerformanceTest, WordsWithoutADictionaryIdentityStillUseTheReading)
{
    // Anki-sourced words carry entry id 0 and have nothing else to be told
    // apart by. They must keep behaving exactly as before.
    store_->upsertWordPerformance(0, "ねこ", "猫", 1, 0, 1.0f, 1.0f);
    store_->upsertWordPerformance(0, "ねこ", "猫", 1, 0, 1.0f, 1.0f);

    EXPECT_EQ(store_->wordPerformanceCount(), 1) << "same reading, no entry id: one row";
    const auto wp = store_->getWordPerformance(0, "ねこ");
    EXPECT_EQ(wp.timesShown, 2);
    EXPECT_EQ(wp.timesCorrect, 2);
}

TEST_F(WordPerformanceTest, ALegacyRowIsAdoptedOnceByTheFirstEntryIdThatMatches)
{
    // A pre-schema-5 database has rows with entry id 0 that were earned by
    // *some* member of the family. Handing them to the first word that turns
    // up is a guess, but it is the same guess the old code made on every
    // write, and it is made only once. The alternative - dropping the row -
    // throws real history away.
    store_->upsertWordPerformance(0, "こうしょう", "交渉", 1, 0, 1.0f, 1.0f);
    ASSERT_EQ(store_->wordPerformanceCount(), 1);

    store_->upsertWordPerformance(2001, "こうしょう", "交渉", 1, 0, 1.0f, 1.0f);

    EXPECT_EQ(store_->wordPerformanceCount(), 1) << "the legacy row was adopted, not duplicated";
    const auto adopted = store_->getWordPerformance(2001, "こうしょう");
    EXPECT_EQ(adopted.entryId, 2001u);
    EXPECT_EQ(adopted.timesShown, 2) << "the history carried across";

    // A different member of the family now gets its own row rather than
    // inheriting the first one's past.
    store_->upsertWordPerformance(2002, "こうしょう", "高尚", 0, 1, 1.0f, 1.0f);
    EXPECT_EQ(store_->wordPerformanceCount(), 2);
    EXPECT_EQ(store_->getWordPerformance(2002, "こうしょう").timesShown, 1);
}

TEST_F(WordPerformanceTest, LookupPrefersTheExactEntryOverALegacyRow)
{
    // Both kinds of row exist during the transition. A word with its own
    // history must never read a legacy row instead.
    store_->upsertWordPerformance(0, "はし", "橋", 5, 0, 1.0f, 4.0f);
    // Insert the entry-keyed row directly: going through upsert would adopt
    // the legacy row, which is the behaviour the previous test covers.
    {
        SQLite::Database db(path_.string(), SQLite::OPEN_READWRITE);
        db.exec("INSERT INTO word_performance (entry_id, reading, surface, times_shown, weight_boost) "
                "VALUES (3001, 'はし', '箸', 1, 1.0)");
    }

    const auto exact = store_->getWordPerformance(3001, "はし");
    EXPECT_EQ(exact.entryId, 3001u);
    EXPECT_EQ(exact.surface, "箸");
    EXPECT_EQ(exact.timesShown, 1) << "read the legacy row instead of its own";
}

TEST_F(WordPerformanceTest, AnUnseenWordReadsAsNeutral)
{
    // computeNewWordWeight now starts from whatever this returns, so a
    // default-constructed weight of 1.0 is load-bearing rather than cosmetic.
    const auto wp = store_->getWordPerformance(9999, "みず");
    EXPECT_EQ(wp.timesShown, 0);
    EXPECT_FLOAT_EQ(wp.weightBoost, 1.0f);
}

TEST_F(WordPerformanceTest, TheScheduleReportsWordsThatAreNotYetDue)
{
    // dueForReview() alone can only add urgency. Holding a word back until its
    // interval has elapsed needs the words that are NOT due, which is what
    // reviewSchedule() exists for.
    const auto now = static_cast<std::int64_t>(std::time(nullptr));

    KotobaStore::ReviewRow overdue;
    overdue.entryId = 11;
    overdue.surface = "水";
    overdue.reading = "みず";
    overdue.dueUnix = now - 86400;
    ASSERT_TRUE(store_->saveReviewState(overdue));

    KotobaStore::ReviewRow future;
    future.entryId = 12;
    future.surface = "火";
    future.reading = "ひ";
    future.dueUnix = now + std::int64_t{86400} * 10;
    ASSERT_TRUE(store_->saveReviewState(future));

    const auto due = store_->dueForReview(now, 0);
    ASSERT_EQ(due.size(), 1u) << "limit 0 must mean every due word here too";
    EXPECT_EQ(due.front().entryId, 11u);

    const auto schedule = store_->reviewSchedule();
    EXPECT_EQ(schedule.size(), 2u) << "the schedule includes what is not yet due";

    bool sawFuture = false;
    for (const auto &entry : schedule)
    {
        if (entry.entryId == 12)
        {
            sawFuture = true;
            EXPECT_GT(entry.dueUnix, now);
        }
    }
    EXPECT_TRUE(sawFuture);
}
} // namespace
