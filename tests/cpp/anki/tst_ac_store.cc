/**
 * @file tst_ac_store.cc
 * @brief Unit tests for ac_store.hh/cc — SQLite repository.
 *
 * Covers schema creation, study_items CRUD, exported_notes CRUD,
 * sync_meta, upsert idempotency, and query filters.
 */

#include <cstdint>
#include <gtest/gtest.h>
#include "nihongo/anki/ac_store.hh"
#include <algorithm>
#include <filesystem>
#include <chrono>
#include <string>

using namespace Anki;

// ═══════════════════════════ Test Fixture ════════════════════════════════

class AcStoreTest : public ::testing::Test
{
  protected:
    std::string dbPath_;
    std::unique_ptr<AcStore> store_;

    void SetUp() override
    {
        dbPath_ =
            (std::filesystem::temp_directory_path() /
             ("ac_store_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".db3"))
                .string();
        store_ = std::make_unique<AcStore>(dbPath_);
    }

    void TearDown() override
    {
        store_.reset();
        std::filesystem::remove(dbPath_);
    }

    StudyItemData makeStudyItem(int64_t ankiNoteId, const std::string &surface, const std::string &deck = "Japanese")
    {
        StudyItemData item;
        item.ankiNoteId = ankiNoteId;
        item.surface = surface;
        item.reading = surface + "_reading";
        item.meaning = surface + "_meaning";
        item.deckName = deck;
        item.modelName = "KaiwaLens Vocab";
        item.tags = "kaiwalens";
        item.jlptLevel = "N5";
        return item;
    }
};

// ═══════════════════════ Schema & Construction ══════════════════════════

TEST_F(AcStoreTest, CreatesDatabase)
{
    EXPECT_TRUE(std::filesystem::exists(dbPath_));
}

TEST_F(AcStoreTest, SchemaIsIdempotent)
{
    // Creating a second store on the same DB should not throw
    auto store2 = std::make_unique<AcStore>(dbPath_);
    EXPECT_TRUE(store2 != nullptr);
}

// ═══════════════════════ Study Items (Import/Read) ═══════════════════════

TEST_F(AcStoreTest, InsertAndQueryStudyItem)
{
    auto item = makeStudyItem(100, "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
    store_->insertOrReplaceStudyItem(item);

    auto results = store_->queryStudyItems();
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].ankiNoteId, 100);
    EXPECT_EQ(results[0].surface, "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
    EXPECT_EQ(results[0].reading, "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b_reading");
}

TEST_F(AcStoreTest, UpsertSameNoteId)
{
    auto item = makeStudyItem(100, "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
    store_->insertOrReplaceStudyItem(item);

    // Update meaning
    item.meaning = "to eat (updated)";
    store_->insertOrReplaceStudyItem(item);

    auto results = store_->queryStudyItems();
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].meaning, "to eat (updated)");
}

TEST_F(AcStoreTest, QueryOrderedByAnkiNoteIdAsc)
{
    store_->insertOrReplaceStudyItem(makeStudyItem(300, "c"));
    store_->insertOrReplaceStudyItem(makeStudyItem(100, "a"));
    store_->insertOrReplaceStudyItem(makeStudyItem(200, "b"));

    auto results = store_->queryStudyItems();
    ASSERT_EQ(results.size(), 3u);
    EXPECT_EQ(results[0].ankiNoteId, 100);
    EXPECT_EQ(results[1].ankiNoteId, 200);
    EXPECT_EQ(results[2].ankiNoteId, 300);
}

TEST_F(AcStoreTest, QueryWithLimit)
{
    for (int32_t i = 0; i < 10; ++i)
    {
        store_->insertOrReplaceStudyItem(makeStudyItem(100 + i, "item_" + std::to_string(i)));
    }

    auto results = store_->queryStudyItems("", "", 5);
    EXPECT_EQ(results.size(), 5u);
}

TEST_F(AcStoreTest, QueryWithDeckFilter)
{
    store_->insertOrReplaceStudyItem(makeStudyItem(100, "a", "Japanese"));
    store_->insertOrReplaceStudyItem(makeStudyItem(200, "b", "Mining"));
    store_->insertOrReplaceStudyItem(makeStudyItem(300, "c", "Japanese"));

    auto results = store_->queryStudyItems("Japanese");
    ASSERT_EQ(results.size(), 2u);
    EXPECT_EQ(results[0].deckName, "Japanese");
    EXPECT_EQ(results[1].deckName, "Japanese");
}

TEST_F(AcStoreTest, QueryWithTagFilter)
{
    auto item1 = makeStudyItem(100, "a");
    item1.tags = "kaiwalens kaiwalens::jlpt-n5";
    store_->insertOrReplaceStudyItem(item1);

    auto item2 = makeStudyItem(200, "b");
    item2.tags = "custom_tag";
    store_->insertOrReplaceStudyItem(item2);

    auto results = store_->queryStudyItems("", "jlpt-n5");
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].ankiNoteId, 100);
}

TEST_F(AcStoreTest, GetStudyItemCount)
{
    for (int32_t i = 0; i < 5; ++i)
    {
        store_->insertOrReplaceStudyItem(makeStudyItem(100 + i, "item_" + std::to_string(i)));
    }
    EXPECT_EQ(store_->getStudyItemCount(), 5);
}

TEST_F(AcStoreTest, GetStudyItemCountWithDeckFilter)
{
    store_->insertOrReplaceStudyItem(makeStudyItem(100, "a", "Japanese"));
    store_->insertOrReplaceStudyItem(makeStudyItem(200, "b", "Mining"));

    EXPECT_EQ(store_->getStudyItemCount("Japanese"), 1);
    EXPECT_EQ(store_->getStudyItemCount("Mining"), 1);
    EXPECT_EQ(store_->getStudyItemCount("NonExistent"), 0);
}

TEST_F(AcStoreTest, GetStudyItemById)
{
    auto item = makeStudyItem(100, "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
    store_->insertOrReplaceStudyItem(item);

    auto results = store_->queryStudyItems();
    ASSERT_EQ(results.size(), 1u);
    int64_t localId = results[0].id;

    auto found = store_->getStudyItemById(localId);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->ankiNoteId, 100);
    EXPECT_EQ(found->surface, "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
}

TEST_F(AcStoreTest, GetStudyItemByIdNotFound)
{
    auto found = store_->getStudyItemById(99999);
    EXPECT_FALSE(found.has_value());
}

TEST_F(AcStoreTest, InsertManyStudyItems)
{
    for (int32_t i = 0; i < 100; ++i)
    {
        store_->insertOrReplaceStudyItem(makeStudyItem(1000 + i, "item_" + std::to_string(i)));
    }
    EXPECT_EQ(store_->getStudyItemCount(), 100);

    auto results = store_->queryStudyItems("", "", 10);
    EXPECT_EQ(results.size(), 10u);
    // First item should be ankiNoteId 1000
    EXPECT_EQ(results[0].ankiNoteId, 1000);
}

// ═══════════════════════ Exported Notes (Write Path) ═════════════════════

TEST_F(AcStoreTest, InsertExportedNote)
{
    ExportedNoteData note;
    note.surface = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b";
    note.deckName = "Japanese";
    note.modelName = "KaiwaLens Vocab";
    note.status = "pending";

    int64_t rowId = store_->insertExportedNote(note);
    EXPECT_GT(rowId, 0);
}

TEST_F(AcStoreTest, UpdateExportedNoteStatus)
{
    ExportedNoteData note;
    note.surface = "test";
    note.deckName = "Japanese";
    note.modelName = "Basic";
    note.status = "pending";

    int64_t rowId = store_->insertExportedNote(note);
    store_->updateExportedNoteStatus(rowId, "confirmed", 12345);

    // Verify status updated by checking findExportedNote
    EXPECT_TRUE(store_->findExportedNote("test", "Japanese"));
}

TEST_F(AcStoreTest, FindExportedNoteByDecAndSurface)
{
    ExportedNoteData note;
    note.surface = "abc";
    note.deckName = "Japanese";
    note.modelName = "Basic";
    note.status = "pending";

    int64_t rowId = store_->insertExportedNote(note);
    store_->updateExportedNoteStatus(rowId, "confirmed", 100);

    EXPECT_TRUE(store_->findExportedNote("abc", "Japanese"));
    EXPECT_FALSE(store_->findExportedNote("abc", "OtherDeck"));
    EXPECT_FALSE(store_->findExportedNote("xyz", "Japanese"));
}

// Spec 022 US3: the strip colours a saved word as at least Learning, so
// "saved" must mean Anki has it - not that an export was attempted.
TEST_F(AcStoreTest, HasNoteForCountsOnlyWhatAnkiHas)
{
    ExportedNoteData note;
    note.deckName = "Japanese";
    note.modelName = "Basic";
    note.status = "pending";

    note.surface = "pending";
    store_->insertExportedNote(note);
    note.surface = "failed";
    store_->updateExportedNoteStatus(store_->insertExportedNote(note), "failed", 0, "unreachable");
    note.surface = "confirmed";
    store_->updateExportedNoteStatus(store_->insertExportedNote(note), "confirmed", 7);
    note.surface = "duplicate";
    note.deckName = "Other deck";
    store_->updateExportedNoteStatus(store_->insertExportedNote(note), "duplicate");
    store_->insertOrReplaceStudyItem(makeStudyItem(42, "imported"));

    EXPECT_FALSE(store_->hasNoteFor("pending"));
    EXPECT_FALSE(store_->hasNoteFor("failed"));
    EXPECT_TRUE(store_->hasNoteFor("confirmed"));
    EXPECT_TRUE(store_->hasNoteFor("duplicate")) << "any deck";
    EXPECT_TRUE(store_->hasNoteFor("imported")) << "a word imported from Anki is in the flashcards too";
    EXPECT_FALSE(store_->hasNoteFor("never"));
}

// ═══════════════════════ Sync Meta ══════════════════════════════════════

TEST_F(AcStoreTest, SyncMetaReadWriteRoundtrip)
{
    store_->writeSyncMeta("last_import_timestamp", "1700000000");
    auto val = store_->readSyncMeta("last_import_timestamp");
    EXPECT_EQ(val, "1700000000");
}

TEST_F(AcStoreTest, SyncMetaMissing)
{
    auto val = store_->readSyncMeta("nonexistent_key");
    EXPECT_TRUE(val.empty());
}

TEST_F(AcStoreTest, SyncMetaOverwrite)
{
    store_->writeSyncMeta("count", "10");
    store_->writeSyncMeta("count", "20");
    EXPECT_EQ(store_->readSyncMeta("count"), "20");
}

// ── The deck list, offline ──────────────────────────────────────────────
//
// The Deck dropdown used to be filled by an AnkiConnect call, so with Anki
// closed it offered "All decks" and nothing else — while the cache held
// cards from five decks and the word pool was already being built from
// them. These names are what makes that dropdown work offline.

TEST_F(AcStoreTest, DistinctDeckNamesComeBackFromTheCache)
{
    store_->insertOrReplaceStudyItem(makeStudyItem(1, "a", "N4 studying"));
    store_->insertOrReplaceStudyItem(makeStudyItem(2, "b", "N4 studying"));
    store_->insertOrReplaceStudyItem(makeStudyItem(3, "c", "Bakuon!"));

    auto decks = store_->getDistinctDeckNames();
    ASSERT_EQ(decks.size(), 2u) << "two decks, three cards — the list is of decks";
    EXPECT_NE(std::find(decks.begin(), decks.end(), "N4 studying"), decks.end());
    EXPECT_NE(std::find(decks.begin(), decks.end(), "Bakuon!"), decks.end());
}

TEST_F(AcStoreTest, AnEmptyCacheNamesNoDecks)
{
    // The honest empty case: nothing imported yet, so nothing to offer —
    // the caller falls back to asking Anki rather than showing a lie.
    EXPECT_TRUE(store_->getDistinctDeckNames().empty());
}
