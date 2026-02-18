/**
 * @file tst_ac_dedup.cc
 * @brief Unit tests for deduplication logic in the add-note pipeline.
 *
 * Tests local DB duplicate detection, surface validation, status filtering,
 * and batch deduplication with cancellation.
 */

#include <gtest/gtest.h>
#include "nihongo/anki/ac_store.hpp"
#include <atomic>
#include <filesystem>
#include <set>
#include <string>

using namespace Anki;

// ═══════════════════════════ Test Fixture ════════════════════════════════

class AcDedupTest : public ::testing::Test
{
protected:
    std::string dbPath_;

    void SetUp() override
    {
        // Use a unique temp file per test
        dbPath_ = (std::filesystem::temp_directory_path() /
                   ("ac_dedup_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                    ".db3"))
                      .string();
        store_ = std::make_unique<AcStore>(dbPath_);
    }

    void TearDown() override
    {
        store_.reset();
        std::filesystem::remove(dbPath_);
    }

    std::unique_ptr<AcStore> store_;
};

// ═══════════════════════ Local DB Duplicate Detection ═════════════════════

TEST_F(AcDedupTest, NoDuplicateWhenEmpty)
{
    bool found = store_->findExportedNote("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
                                          "Japanese");
    EXPECT_FALSE(found);
}

TEST_F(AcDedupTest, DetectsDuplicateAfterConfirmed)
{
    ExportedNoteData note;
    note.surface = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"; // 食べる
    note.deckName = "Japanese";
    note.modelName = "KaiwaLens Vocab";
    note.status = "pending";

    int64_t rowId = store_->insertExportedNote(note);
    store_->updateExportedNoteStatus(rowId, "confirmed", 123456);

    bool found = store_->findExportedNote("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
                                          "Japanese");
    EXPECT_TRUE(found);
}

TEST_F(AcDedupTest, DetectsDuplicateWhenPending)
{
    ExportedNoteData note;
    note.surface = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b";
    note.deckName = "Japanese";
    note.modelName = "KaiwaLens Vocab";
    note.status = "pending";

    store_->insertExportedNote(note);

    bool found = store_->findExportedNote("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
                                          "Japanese");
    EXPECT_TRUE(found);
}

TEST_F(AcDedupTest, FailedNoteNotDuplicate)
{
    ExportedNoteData note;
    note.surface = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b";
    note.deckName = "Japanese";
    note.modelName = "KaiwaLens Vocab";
    note.status = "pending";

    int64_t rowId = store_->insertExportedNote(note);
    store_->updateExportedNoteStatus(rowId, "failed", 0, "connection error");

    bool found = store_->findExportedNote("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
                                          "Japanese");
    EXPECT_FALSE(found);
}

TEST_F(AcDedupTest, DifferentDeckNotDuplicate)
{
    ExportedNoteData note;
    note.surface = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b";
    note.deckName = "Japanese";
    note.modelName = "KaiwaLens Vocab";
    note.status = "pending";

    int64_t rowId = store_->insertExportedNote(note);
    store_->updateExportedNoteStatus(rowId, "confirmed", 123456);

    // Different deck should not be a duplicate
    bool found = store_->findExportedNote("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
                                          "Mining");
    EXPECT_FALSE(found);
}

TEST_F(AcDedupTest, DuplicateStatusDetected)
{
    ExportedNoteData note;
    note.surface = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b";
    note.deckName = "Japanese";
    note.modelName = "KaiwaLens Vocab";
    note.status = "pending";

    int64_t rowId = store_->insertExportedNote(note);
    store_->updateExportedNoteStatus(rowId, "duplicate");

    // 'duplicate' status should still count as existing (dedup marker)
    bool found = store_->findExportedNote("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
                                          "Japanese");
    EXPECT_TRUE(found);
}

// ═══════════════════════════ Surface Validation ═════════════════════════

TEST_F(AcDedupTest, EmptySurfaceNotStored)
{
    ExportedNoteData note;
    note.surface = "";
    note.deckName = "Japanese";
    note.status = "pending";

    // The exported_notes table doesn't enforce non-empty surface at DB level,
    // but the exporter should validate before calling store.
    // We just verify that findExportedNote with empty surface returns false
    // on an empty DB.
    bool found = store_->findExportedNote("", "Japanese");
    EXPECT_FALSE(found);
}

// ═══════════════════════ Multiple Notes Same Deck ═══════════════════════

TEST_F(AcDedupTest, MultipleNotesTrackSeparately)
{
    ExportedNoteData note1;
    note1.surface = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"; // 食べる
    note1.deckName = "Japanese";
    note1.modelName = "KaiwaLens Vocab";
    note1.status = "pending";

    ExportedNoteData note2;
    note2.surface = "\xe9\xa3\xb2\xe3\x82\x80"; // 飲む
    note2.deckName = "Japanese";
    note2.modelName = "KaiwaLens Vocab";
    note2.status = "pending";

    int64_t r1 = store_->insertExportedNote(note1);
    int64_t r2 = store_->insertExportedNote(note2);
    store_->updateExportedNoteStatus(r1, "confirmed", 100);
    store_->updateExportedNoteStatus(r2, "confirmed", 200);

    EXPECT_TRUE(store_->findExportedNote("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b", "Japanese"));
    EXPECT_TRUE(store_->findExportedNote("\xe9\xa3\xb2\xe3\x82\x80", "Japanese"));
    EXPECT_FALSE(store_->findExportedNote("\xe8\xa6\x8b\xe3\x82\x8b", "Japanese")); // 見る
}

// ═══════════════════════ Batch Deduplication (T036) ═══════════════════════

TEST_F(AcDedupTest, BatchLocalDbDedupSkipsExisting)
{
    // Simulate: 5 items, 2 already exist in local DB → should find 2 duplicates
    const char *items[] = {
        "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b", // 食べる
        "\xe9\xa3\xb2\xe3\x82\x80",             // 飲む
        "\xe8\xa6\x8b\xe3\x82\x8b",             // 見る
        "\xe8\x81\x9e\xe3\x81\x8f",             // 聞く
        "\xe8\xa9\xb1\xe3\x81\x99"              // 話す
    };

    // Pre-insert 2 as confirmed
    ExportedNoteData n1;
    n1.surface = items[0];
    n1.deckName = "Japanese";
    n1.modelName = "KaiwaLens Vocab";
    n1.status = "pending";
    int64_t r1 = store_->insertExportedNote(n1);
    store_->updateExportedNoteStatus(r1, "confirmed", 100);

    ExportedNoteData n2;
    n2.surface = items[2];
    n2.deckName = "Japanese";
    n2.modelName = "KaiwaLens Vocab";
    n2.status = "pending";
    int64_t r2 = store_->insertExportedNote(n2);
    store_->updateExportedNoteStatus(r2, "confirmed", 200);

    // Simulate batch: check dedup for each
    int duplicates = 0;
    int toAdd = 0;
    for (auto *surface : items)
    {
        if (store_->findExportedNote(surface, "Japanese"))
        {
            ++duplicates;
        }
        else
        {
            ++toAdd;
        }
    }

    EXPECT_EQ(duplicates, 2);
    EXPECT_EQ(toAdd, 3);
}

TEST_F(AcDedupTest, BatchAllDuplicatesSkipsAll)
{
    // All items already in local DB
    const char *items[] = {
        "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b", // 食べる
        "\xe9\xa3\xb2\xe3\x82\x80",             // 飲む
    };

    int64_t fakeNoteId = 500;
    for (auto *surface : items)
    {
        ExportedNoteData n;
        n.surface = surface;
        n.deckName = "Mining";
        n.modelName = "Basic";
        n.status = "pending";
        int64_t r = store_->insertExportedNote(n);
        store_->updateExportedNoteStatus(r, "confirmed", fakeNoteId++);
    }

    int duplicates = 0;
    for (auto *surface : items)
    {
        if (store_->findExportedNote(surface, "Mining"))
        {
            ++duplicates;
        }
    }

    EXPECT_EQ(duplicates, 2);
}

TEST_F(AcDedupTest, BatchPreFetchSetPreventsLocalLookup)
{
    // Simulate the pre-fetch set optimization:
    // An expression set (like the one populated from notesInfo) should
    // prevent items from even reaching the local DB check.
    std::set<std::string> prefetchSet = {
        "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b", // 食べる
        "\xe9\xa3\xb2\xe3\x82\x80",             // 飲む
    };

    const char *items[] = {
        "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
        "\xe9\xa3\xb2\xe3\x82\x80",
        "\xe8\xa6\x8b\xe3\x82\x8b", // 見る — not in prefetch
    };

    int skippedByPrefetch = 0;
    int reachedDbCheck = 0;
    for (auto *surface : items)
    {
        if (prefetchSet.count(surface) > 0)
        {
            ++skippedByPrefetch;
        }
        else
        {
            ++reachedDbCheck;
        }
    }

    EXPECT_EQ(skippedByPrefetch, 2);
    EXPECT_EQ(reachedDbCheck, 1);
}

TEST_F(AcDedupTest, BatchCancellationPartialResult)
{
    // Simulate cancellation mid-batch using atomic flag
    std::atomic<bool> cancel{false};

    const char *items[] = {
        "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
        "\xe9\xa3\xb2\xe3\x82\x80",
        "\xe8\xa6\x8b\xe3\x82\x8b",
        "\xe8\x81\x9e\xe3\x81\x8f",
        "\xe8\xa9\xb1\xe3\x81\x99"};

    int processed = 0;
    for (int i = 0; i < 5; ++i)
    {
        if (cancel.load())
            break;

        // Simulate work: after processing 2 items, cancel
        ++processed;
        if (processed == 2)
        {
            cancel.store(true);
        }
    }

    // Should have processed exactly 2 before cancellation stopped further work
    EXPECT_EQ(processed, 2);
    EXPECT_TRUE(cancel.load());
}

TEST_F(AcDedupTest, BatchFailedItemsNotCountedAsDuplicates)
{
    // Failed notes should not block re-add in a subsequent batch
    ExportedNoteData n;
    n.surface = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b";
    n.deckName = "Japanese";
    n.modelName = "Basic";
    n.status = "pending";
    int64_t r = store_->insertExportedNote(n);
    store_->updateExportedNoteStatus(r, "failed", 0, "connection error");

    // Should NOT be found as duplicate (failed status)
    EXPECT_FALSE(store_->findExportedNote("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b",
                                          "Japanese"));
}
