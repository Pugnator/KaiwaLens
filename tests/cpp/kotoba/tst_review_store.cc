/**
 * @file tst_review_store.cc
 * @brief The review schema against a real SQLite database.
 *
 * KotobaStore had no tests at all before this (docs/TESTS.md), which is part
 * of why word_performance's reading key survived as long as it did: nothing
 * ever asked it to tell 急 from 球.
 *
 * The test that matters most here is TellsHomophonesApart. Everything else is
 * round-tripping; that one pins the reason review_state exists.
 *
 * Uses a temporary database file rather than :memory: so the schema is
 * exercised the way it will be in production, including the migration path.
 */
#include <gtest/gtest.h>

#include "nihongo/kotoba_store.hpp"
#include "nihongo/review_scheduler.hpp"

#include <filesystem>
#include <random>
#include <string>

namespace
{
using Kotoba::KotobaStore;
using Review::Grade;
using Review::Tier;

/// A fresh database per test, removed afterwards. Named by random suffix so a
/// crashed run cannot poison the next one.
class ReviewStoreTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        path_ = std::filesystem::temp_directory_path() /
                ("kaiwa-review-test-" + std::to_string(std::random_device{}()) + ".db3");
        store_ = std::make_unique<KotobaStore>(path_.string());
        ASSERT_TRUE(store_->migrate()) << "migration to schema 4 failed";
    }

    void TearDown() override
    {
        store_.reset();
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    KotobaStore::ReviewRow makeRow(std::uint32_t id, const std::string &surface, const std::string &reading)
    {
        KotobaStore::ReviewRow row;
        row.entryId = id;
        row.surface = surface;
        row.reading = reading;
        row.state.reps = 2;
        row.state.ease = 2.4;
        row.state.intervalDays = 6.0;
        row.state.tier = Tier::CuedRecall;
        row.lastReviewedUnix = 1'000'000;
        row.dueUnix = 1'000'000 + 6 * 86400;
        return row;
    }

    std::filesystem::path path_;
    std::unique_ptr<KotobaStore> store_;
};

TEST_F(ReviewStoreTest, AnUnknownWordHasNoState)
{
    EXPECT_FALSE(store_->loadReviewState(4242).has_value());
}

TEST_F(ReviewStoreTest, StateSurvivesARoundTrip)
{
    const auto row = makeRow(1001, "\xE9\xA3\x9F\xE3\x81\xB9\xE3\x82\x8B", "\xE3\x81\x9F\xE3\x81\xB9\xE3\x82\x8B");
    ASSERT_TRUE(store_->saveReviewState(row));

    const auto loaded = store_->loadReviewState(1001);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->entryId, row.entryId);
    EXPECT_EQ(loaded->surface, row.surface);
    EXPECT_EQ(loaded->reading, row.reading);
    EXPECT_EQ(loaded->state.reps, row.state.reps);
    EXPECT_DOUBLE_EQ(loaded->state.ease, row.state.ease);
    EXPECT_DOUBLE_EQ(loaded->state.intervalDays, row.state.intervalDays);
    EXPECT_EQ(loaded->state.tier, row.state.tier);
    EXPECT_EQ(loaded->lastReviewedUnix, row.lastReviewedUnix);
    EXPECT_EQ(loaded->dueUnix, row.dueUnix);
}

TEST_F(ReviewStoreTest, TellsHomophonesApart)
{
    // The whole reason this table is keyed on the entry id. きゅう is five
    // different words; word_performance stores one row for all of them, so
    // answering 急 marks 球, 給, 旧 and 九 as practised too, and `surface` ends
    // up as whichever was seen last.
    //
    // Homophone Duel is an entire game mode built on these being distinct.
    // A scheduler that could not tell them apart would stop showing words the
    // learner has never once seen.
    const std::string kyuu = "\xE3\x81\x8D\xE3\x82\x85\xE3\x81\x86"; // きゅう
    struct Word
    {
        std::uint32_t id;
        const char *surface;
    };
    const Word family[] = {
        {2001, "\xE6\x80\xA5"}, // 急
        {2002, "\xE7\x90\xA3"}, // 球
        {2003, "\xE7\xB5\xA6"}, // 給
        {2004, "\xE6\x97\xA7"}, // 旧
        {2005, "\xE4\xB9\x9D"}, // 九
    };

    for (const auto &w : family)
    {
        ASSERT_TRUE(store_->saveReviewState(makeRow(w.id, w.surface, kyuu)));
    }

    // Practising one must leave the other four exactly where they were.
    auto hurry = store_->loadReviewState(2001); // 急
    ASSERT_TRUE(hurry.has_value());
    hurry->state = Review::review(hurry->state, Grade::Easy, Tier::Production);
    hurry->state.reps = 9;
    ASSERT_TRUE(store_->saveReviewState(*hurry));

    for (const auto &w : family)
    {
        const auto loaded = store_->loadReviewState(w.id);
        ASSERT_TRUE(loaded.has_value()) << w.surface;
        EXPECT_EQ(loaded->surface, std::string(w.surface)) << "surface was overwritten by a homophone";
        if (w.id == 2001)
        {
            EXPECT_EQ(loaded->state.reps, 9);
        }
        else
        {
            EXPECT_EQ(loaded->state.reps, 2) << w.surface << " was advanced by another word's answer";
        }
    }
}

TEST_F(ReviewStoreTest, DueListIsOrderedByHowOverdueAndExcludesGraduates)
{
    constexpr std::int64_t kNow = 2'000'000;
    auto soon = makeRow(3001, "a", "a");
    soon.dueUnix = kNow - 100; // just due
    auto veryOverdue = makeRow(3002, "b", "b");
    veryOverdue.dueUnix = kNow - 500'000; // long overdue
    auto notYet = makeRow(3003, "c", "c");
    notYet.dueUnix = kNow + 500'000;
    auto done = makeRow(3004, "d", "d");
    done.dueUnix = kNow - 900'000;
    done.graduated = true;

    for (const auto &r : {soon, veryOverdue, notYet, done})
    {
        ASSERT_TRUE(store_->saveReviewState(r));
    }

    const auto due = store_->dueForReview(kNow, 10);
    ASSERT_EQ(due.size(), 2u) << "a word not yet due, or already graduated, must not be queued";
    EXPECT_EQ(due[0].entryId, 3002u) << "the most overdue word comes first";
    EXPECT_EQ(due[1].entryId, 3001u);
}

TEST_F(ReviewStoreTest, DueListRespectsItsLimit)
{
    constexpr std::int64_t kNow = 2'000'000;
    for (std::uint32_t i = 0; i < 20; ++i)
    {
        auto r = makeRow(4000 + i, "x", "x");
        r.dueUnix = kNow - static_cast<std::int64_t>(i) - 1;
        ASSERT_TRUE(store_->saveReviewState(r));
    }
    EXPECT_EQ(store_->dueForReview(kNow, 5).size(), 5u);
}

TEST_F(ReviewStoreTest, TheReviewLogIsAppendOnlyAndCounts)
{
    EXPECT_EQ(store_->reviewLogSize(), 0);

    KotobaStore::ReviewEvent e;
    e.entryId = 5001;
    e.reviewedAtUnix = 1'700'000'000;
    e.mode = "KanjiDuel";
    e.tier = Tier::Recognition;
    e.grade = Grade::Good;
    e.intervalDaysTested = 6.0;
    e.easeBefore = 2.5;

    ASSERT_TRUE(store_->logReview(e));
    ASSERT_TRUE(store_->logReview(e)); // the same word twice is two reviews
    EXPECT_EQ(store_->reviewLogSize(), 2) << "the log records events, it does not upsert state";
}

TEST_F(ReviewStoreTest, RefusesRowsWithoutAnEntryId)
{
    // Entry id 0 means "we do not know which word this is". Storing it would
    // put every unidentified word into one row - the exact failure this table
    // exists to avoid.
    KotobaStore::ReviewRow row;
    row.surface = "x";
    row.reading = "x";
    EXPECT_FALSE(store_->saveReviewState(row));

    KotobaStore::ReviewEvent event;
    event.mode = "Cloze";
    EXPECT_FALSE(store_->logReview(event));
    EXPECT_EQ(store_->reviewLogSize(), 0);
}

TEST_F(ReviewStoreTest, MigrationIsIdempotent)
{
    // migrate() runs on every launch; a second call must not throw, duplicate
    // or reset anything.
    const auto row = makeRow(6001, "s", "r");
    ASSERT_TRUE(store_->saveReviewState(row));
    EXPECT_TRUE(store_->migrate());
    EXPECT_TRUE(store_->migrate());
    const auto loaded = store_->loadReviewState(6001);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->state.reps, row.state.reps);
}
} // namespace
