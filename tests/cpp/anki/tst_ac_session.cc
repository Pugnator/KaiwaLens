/**
 * @file tst_ac_session.cc
 * @brief Unit tests for ac_session.hh/cc — deterministic session shuffle.
 *
 * Tests seed-based determinism, different seeds produce different orders,
 * limit < total returns stable subset, and edge cases.
 */

#include <cstdint>
#include <gtest/gtest.h>
#include "nihongo/anki/ac_store.hh"
#include "nihongo/anki/ac_session.hh"
#include <nihongo/anki/ac_types.h>
#include <filesystem>
#include <chrono>
#include <cstdlib>
#include <cstring>

using namespace Anki;

// ═══════════════════════════ Test Fixture ════════════════════════════════

class AcSessionTest : public ::testing::Test
{
  protected:
    std::string dbPath_;
    std::unique_ptr<AcStore> store_;

    void SetUp() override
    {
        dbPath_ = (std::filesystem::temp_directory_path() /
                   ("ac_session_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                    ".db3"))
                      .string();
        store_ = std::make_unique<AcStore>(dbPath_);
        populateItems(15);
    }

    void TearDown() override
    {
        store_.reset();
        std::filesystem::remove(dbPath_);
    }

    void populateItems(int32_t count)
    {
        for (int32_t i = 0; i < count; ++i)
        {
            StudyItemData item;
            item.ankiNoteId = 1000 + i;
            item.surface = "word_" + std::to_string(i);
            item.reading = "reading_" + std::to_string(i);
            item.meaning = "meaning_" + std::to_string(i);
            item.deckName = "Japanese";
            item.modelName = "KaiwaLens Vocab";
            item.tags = "kaiwalens";
            item.jlptLevel = "N5";
            store_->insertOrReplaceStudyItem(item);
        }
    }

    void freeItems(AcStudyItem *items, int32_t count)
    {
        if (!items)
        {
            return;
        }
        for (int32_t i = 0; i < count; ++i)
        {
            delete[] const_cast<char *>(items[i].surface);
            delete[] const_cast<char *>(items[i].reading);
            delete[] const_cast<char *>(items[i].meaning);
            delete[] const_cast<char *>(items[i].example_ja);
            delete[] const_cast<char *>(items[i].example_en);
            delete[] const_cast<char *>(items[i].parts_of_speech);
            delete[] const_cast<char *>(items[i].tags);
            delete[] const_cast<char *>(items[i].jlpt_level);
            delete[] const_cast<char *>(items[i].deck);
            delete[] const_cast<char *>(items[i].model);
        }
        delete[] items;
    }

    std::vector<std::string> getSurfaces(AcStudyItem *items, int32_t count)
    {
        std::vector<std::string> result;
        for (int32_t i = 0; i < count; ++i)
        {
            result.push_back(items[i].surface ? items[i].surface : "");
        }
        return result;
    }
};

// ═══════════════════════ Determinism Tests ═══════════════════════════════

TEST_F(AcSessionTest, SameSeedSameOrder)
{
    AcSessionConfig config{};
    config.seed = 42;
    config.limit = 0; // all items
    config.deck_filter = nullptr;
    config.tag_filter = nullptr;

    int32_t count1 = 0, count2 = 0;
    auto *items1 = getSessionItems(*store_, config, &count1);
    auto *items2 = getSessionItems(*store_, config, &count2);

    ASSERT_EQ(count1, 15);
    ASSERT_EQ(count2, 15);

    auto surfaces1 = getSurfaces(items1, count1);
    auto surfaces2 = getSurfaces(items2, count2);
    EXPECT_EQ(surfaces1, surfaces2);

    freeItems(items1, count1);
    freeItems(items2, count2);
}

TEST_F(AcSessionTest, DifferentSeedDifferentOrder)
{
    AcSessionConfig config1{};
    config1.seed = 42;
    config1.limit = 0;

    AcSessionConfig config2{};
    config2.seed = 99;
    config2.limit = 0;

    int32_t count1 = 0, count2 = 0;
    auto *items1 = getSessionItems(*store_, config1, &count1);
    auto *items2 = getSessionItems(*store_, config2, &count2);

    ASSERT_EQ(count1, 15);
    ASSERT_EQ(count2, 15);

    auto surfaces1 = getSurfaces(items1, count1);
    auto surfaces2 = getSurfaces(items2, count2);

    // Different seeds should produce different orders
    // (extremely unlikely to produce same order with 15 items)
    EXPECT_NE(surfaces1, surfaces2);

    freeItems(items1, count1);
    freeItems(items2, count2);
}

TEST_F(AcSessionTest, LimitLessThanTotal)
{
    AcSessionConfig config{};
    config.seed = 42;
    config.limit = 5;

    int32_t count = 0;
    auto *items = getSessionItems(*store_, config, &count);
    EXPECT_EQ(count, 5);

    // Run again — should get same 5 items in same order
    int32_t count2 = 0;
    auto *items2 = getSessionItems(*store_, config, &count2);
    EXPECT_EQ(count2, 5);

    auto s1 = getSurfaces(items, count);
    auto s2 = getSurfaces(items2, count2);
    EXPECT_EQ(s1, s2);

    freeItems(items, count);
    freeItems(items2, count2);
}

TEST_F(AcSessionTest, LimitExceedsTotal)
{
    AcSessionConfig config{};
    config.seed = 42;
    config.limit = 100; // more than the 15 items

    int32_t count = 0;
    auto *items = getSessionItems(*store_, config, &count);
    EXPECT_EQ(count, 15); // should return all 15

    freeItems(items, count);
}

TEST_F(AcSessionTest, EmptyDatabase)
{
    // Create a fresh store with no items
    std::string emptyDbPath = dbPath_ + ".empty";
    auto emptyStore = std::make_unique<AcStore>(emptyDbPath);

    AcSessionConfig config{};
    config.seed = 42;
    config.limit = 0;

    int32_t count = 0;
    auto *items = getSessionItems(*emptyStore, config, &count);
    EXPECT_EQ(count, 0);
    EXPECT_EQ(items, nullptr);

    emptyStore.reset();
    std::filesystem::remove(emptyDbPath);
}

TEST_F(AcSessionTest, SeedZeroUsesTimeBased)
{
    AcSessionConfig config{};
    config.seed = 0; // time-based
    config.limit = 0;

    int32_t count = 0;
    auto *items = getSessionItems(*store_, config, &count);
    EXPECT_EQ(count, 15);

    // Can't verify order determinism with seed=0, but should not crash
    // and should produce some shuffle
    EXPECT_NE(items, nullptr);

    freeItems(items, count);
}

TEST_F(AcSessionTest, ItemFieldsPopulated)
{
    AcSessionConfig config{};
    config.seed = 42;
    config.limit = 1;

    int32_t count = 0;
    auto *items = getSessionItems(*store_, config, &count);
    ASSERT_EQ(count, 1);
    ASSERT_NE(items, nullptr);

    // Verify fields are populated with strdup'd strings
    EXPECT_NE(items[0].surface, nullptr);
    EXPECT_STRNE(items[0].surface, "");
    EXPECT_NE(items[0].reading, nullptr);
    EXPECT_NE(items[0].meaning, nullptr);
    EXPECT_NE(items[0].deck, nullptr);
    EXPECT_STREQ(items[0].deck, "Japanese");
    EXPECT_GT(items[0].anki_note_id, 0);

    freeItems(items, count);
}

TEST_F(AcSessionTest, DeckFilterApplied)
{
    // Add items to a second deck
    for (int32_t i = 0; i < 5; ++i)
    {
        StudyItemData item;
        item.ankiNoteId = 2000 + i;
        item.surface = "mining_" + std::to_string(i);
        item.reading = "r_" + std::to_string(i);
        item.meaning = "m_" + std::to_string(i);
        item.deckName = "Mining";
        item.modelName = "Basic";
        item.tags = "";
        store_->insertOrReplaceStudyItem(item);
    }

    AcSessionConfig config{};
    config.seed = 42;
    config.limit = 0;
    std::string deckFilter = "Mining";
    config.deck_filter = deckFilter.c_str();

    int32_t count = 0;
    auto *items = getSessionItems(*store_, config, &count);
    EXPECT_EQ(count, 5);

    for (int32_t i = 0; i < count; ++i)
    {
        EXPECT_STREQ(items[i].deck, "Mining");
    }

    freeItems(items, count);
}
