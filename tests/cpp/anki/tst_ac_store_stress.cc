/**
 * @file tst_ac_store_stress.cc
 * @brief Stress tests for AcStore — bulk insert, query performance,
 *        upsert idempotency, and session determinism at scale.
 */

#include <cstdint>
#include <gtest/gtest.h>
#include "nihongo/anki/ac_store.hh"
#include "nihongo/anki/ac_session.hh"
#include "nihongo/anki/ankiconnect_api.h"
#include <chrono>
#include <filesystem>
#include <string>

using namespace Anki;

// ═══════════════════════════ Test Fixture ════════════════════════════════

class AcStoreStress : public ::testing::Test
{
  protected:
    std::string dbPath_;

    void SetUp() override
    {
        dbPath_ =
            (std::filesystem::temp_directory_path() /
             ("ac_stress_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".db3"))
                .string();
        store_ = std::make_unique<AcStore>(dbPath_);
    }

    void TearDown() override
    {
        store_.reset();
        std::filesystem::remove(dbPath_);
    }

    StudyItemData makeItem(int64_t noteId, const std::string &surface)
    {
        StudyItemData item;
        item.ankiNoteId = noteId;
        item.surface = surface;
        item.reading = surface + "_reading";
        item.meaning = surface + "_meaning";
        item.deckName = "Japanese";
        item.modelName = "KaiwaLens Vocab";
        item.tags = "kaiwalens";
        item.jlptLevel = "N3";
        return item;
    }

    std::unique_ptr<AcStore> store_;
};

// ═══════════════════════════ Bulk Insert ═════════════════════════════════

TEST_F(AcStoreStress, Insert10000Items)
{
    auto start = std::chrono::steady_clock::now();

    for (int32_t i = 0; i < 10000; ++i)
    {
        auto item = makeItem(1000000 + static_cast<int64_t>(i), "word_" + std::to_string(i));
        store_->insertOrReplaceStudyItem(item);
    }

    auto end = std::chrono::steady_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();

    // Should complete — no hard time assertion, but log it
    RecordProperty("insert_ms", std::to_string(ms));
    EXPECT_EQ(store_->getStudyItemCount(), 10000);

    // Verify query performance
    auto queryStart = std::chrono::steady_clock::now();
    auto items = store_->queryStudyItems("", "", 0);
    auto queryEnd = std::chrono::steady_clock::now();
    auto queryMs = std::chrono::duration_cast<std::chrono::milliseconds>(queryEnd - queryStart).count();

    EXPECT_EQ(items.size(), 10000u);
    // Query should be reasonable (<2000ms for CI environments)
    EXPECT_LT(queryMs, 2000);
}

// ═══════════════════════════ Upsert Idempotency ═════════════════════════

TEST_F(AcStoreStress, Upsert10000SameIds)
{
    // Insert 10K items
    for (int32_t i = 0; i < 10000; ++i)
    {
        auto item = makeItem(2000000 + static_cast<int64_t>(i), "upsert_" + std::to_string(i));
        store_->insertOrReplaceStudyItem(item);
    }

    EXPECT_EQ(store_->getStudyItemCount(), 10000);

    // Upsert same IDs with updated meanings
    for (int32_t i = 0; i < 10000; ++i)
    {
        auto item = makeItem(2000000 + static_cast<int64_t>(i), "upsert_" + std::to_string(i));
        item.meaning = "updated_meaning_" + std::to_string(i);
        store_->insertOrReplaceStudyItem(item);
    }

    // Count should not change
    EXPECT_EQ(store_->getStudyItemCount(), 10000);

    // Verify data was updated
    auto items = store_->queryStudyItems("", "", 1);
    ASSERT_EQ(items.size(), 1u);
    EXPECT_EQ(items[0].meaning.substr(0, 15), "updated_meaning");
}

// ═══════════════════════════ Session Determinism at Scale ═══════════════

TEST_F(AcStoreStress, SessionDeterminismWith10000Items)
{
    for (int32_t i = 0; i < 10000; ++i)
    {
        auto item = makeItem(3000000 + static_cast<int64_t>(i), "session_" + std::to_string(i));
        store_->insertOrReplaceStudyItem(item);
    }

    // Get session with seed
    AcSessionConfig config{};
    config.seed = 12345;
    config.limit = 100; // Take first 100 after shuffle
    config.deck_filter = nullptr;
    config.tag_filter = nullptr;

    int32_t count1 = 0;
    auto *items1 = getSessionItems(*store_, config, &count1);
    ASSERT_EQ(count1, 100);

    // Same seed → same order
    int32_t count2 = 0;
    auto *items2 = getSessionItems(*store_, config, &count2);
    ASSERT_EQ(count2, 100);

    for (int32_t i = 0; i < 100; ++i)
    {
        ASSERT_STREQ(items1[i].surface, items2[i].surface) << "Mismatch at index " << i;
    }

    // The library allocates with new[]; the API frees what it allocated.
    // Freeing by hand with std::free was an allocator mismatch AddressSanitizer
    // reports (spec 026, found while chasing an unrelated exit crash).
    ac_free_items(items1, count1);
    ac_free_items(items2, count2);
}

// ═══════════════════════════ Deck Filter at Scale ═══════════════════════

TEST_F(AcStoreStress, DeckFilterWith5000PerDeck)
{
    // Insert 5K items in "Japanese" and 5K in "Mining"
    for (int32_t i = 0; i < 5000; ++i)
    {
        auto item = makeItem(4000000 + static_cast<int64_t>(i), "jp_" + std::to_string(i));
        item.deckName = "Japanese";
        store_->insertOrReplaceStudyItem(item);

        auto item2 = makeItem(5000000 + static_cast<int64_t>(i), "mining_" + std::to_string(i));
        item2.deckName = "Mining";
        store_->insertOrReplaceStudyItem(item2);
    }

    EXPECT_EQ(store_->getStudyItemCount(), 10000);
    EXPECT_EQ(store_->getStudyItemCount("Japanese"), 5000);
    EXPECT_EQ(store_->getStudyItemCount("Mining"), 5000);

    auto jpItems = store_->queryStudyItems("Japanese", "", 0);
    EXPECT_EQ(jpItems.size(), 5000u);

    auto miningItems = store_->queryStudyItems("Mining", "", 0);
    EXPECT_EQ(miningItems.size(), 5000u);
}
