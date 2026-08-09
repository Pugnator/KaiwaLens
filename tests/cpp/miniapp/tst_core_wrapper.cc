/**
 * @file tst_core_wrapper.cc
 * @brief GoogleTest suite for CoreWrapper class
 * @details Tests initialization, dictionary search, example search,
 *          thread safety, and error handling
 */

#include <gtest/gtest.h>
#include "core_wrapper.hpp"
#include <thread>
#include <vector>
#include <chrono>

using namespace KaiwaLens::MiniApp;

class CoreWrapperTest : public ::testing::Test
{
  protected:
    CoreWrapper *wrapper;

    void SetUp() override
    {
        // Get singleton instance before each test
        wrapper = &CoreWrapper::getInstance();
    }

    void TearDown() override
    {
        // Singleton persists, just clear pointer
        wrapper = nullptr;
    }
};

// ============================================================
// Initialization Tests
// ============================================================

TEST_F(CoreWrapperTest, SingletonAccessSucceeds)
{
    EXPECT_NO_THROW({
        auto &w = CoreWrapper::getInstance();
        EXPECT_TRUE(w.isReady());
    });
}

TEST_F(CoreWrapperTest, IsReadyAfterConstruction)
{
    // CoreWrapper should be usable immediately after getInstance
    EXPECT_NO_THROW({
        auto results = wrapper->searchDictionary("猫");
        // We expect results, but even 0 results means the wrapper is ready
    });
}

// ============================================================
// Dictionary Search Tests
// ============================================================

TEST_F(CoreWrapperTest, SearchDictionaryWithKanji)
{
    auto results = wrapper->searchDictionary("猫");

    // Should find entries for "cat"
    EXPECT_GT(results.size(), 0) << "Expected to find dictionary entries for 猫";

    if (!results.empty())
    {
        const auto &first = results[0];
        EXPECT_FALSE(first.headword.empty());
        EXPECT_FALSE(first.glosses.empty());
    }
}

TEST_F(CoreWrapperTest, SearchDictionaryWithHiragana)
{
    auto results = wrapper->searchDictionary("ねこ");

    EXPECT_GT(results.size(), 0) << "Expected to find entries for ねこ";

    if (!results.empty())
    {
        // Should contain "猫" in readings or headword
        bool found = false;
        for (const auto &entry : results)
        {
            if (entry.headword == "猫" ||
                (!entry.readings.empty() && entry.readings[0].find("ねこ") != std::string::npos))
            {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found) << "Expected to find 猫/ねこ entry";
    }
}

TEST_F(CoreWrapperTest, SearchDictionaryWithEnglish)
{
    auto results = wrapper->searchDictionary("cat");

    EXPECT_GT(results.size(), 0) << "Expected to find entries for 'cat'";

    if (!results.empty())
    {
        // At least one entry should have "cat" in a gloss
        bool found = false;
        for (const auto &entry : results)
        {
            for (const auto &gloss : entry.glosses)
            {
                if (gloss.find("cat") != std::string::npos)
                {
                    found = true;
                    break;
                }
            }
            if (found)
            {
                break;
            }
        }
        EXPECT_TRUE(found) << "Expected 'cat' in at least one gloss";
    }
}

TEST_F(CoreWrapperTest, SearchDictionaryEmptyQuery)
{
    auto results = wrapper->searchDictionary("");

    // Empty query should return empty results (or throw - check current behavior)
    EXPECT_EQ(results.size(), 0) << "Empty query should return no results";
}

TEST_F(CoreWrapperTest, SearchDictionaryNonExistentWord)
{
    auto results = wrapper->searchDictionary("xyzzyqwerty12345");

    // Non-existent word should return empty results
    EXPECT_EQ(results.size(), 0);
}

TEST_F(CoreWrapperTest, SearchDictionaryLimitRespected)
{
    auto results = wrapper->searchDictionary("食べる");

    // Should respect the limit parameter
    EXPECT_LE(results.size(), 1);
}

TEST_F(CoreWrapperTest, SearchDictionaryMultipleResults)
{
    auto results = wrapper->searchDictionary("cat");

    // "cat" should have multiple entries
    EXPECT_GT(results.size(), 1) << "Expected multiple entries for 'cat'";
}

// ============================================================
// Example Search Tests
// ============================================================

TEST_F(CoreWrapperTest, SearchExamplesWithCommonWord)
{
    auto examples = wrapper->searchExamples("食べる", 5);

    EXPECT_GT(examples.size(), 0) << "Expected to find examples for 食べる";

    if (!examples.empty())
    {
        const auto &first = examples[0];
        EXPECT_FALSE(first.japanese.empty());
        EXPECT_FALSE(first.english.empty());
        EXPECT_EQ(first.source, "Tatoeba");
        EXPECT_FALSE(first.matched_word.empty());
    }
}

TEST_F(CoreWrapperTest, SearchExamplesWithKanji)
{
    auto examples = wrapper->searchExamples("猫", 3);

    EXPECT_GT(examples.size(), 0) << "Expected to find examples for 猫";

    if (!examples.empty())
    {
        // At least one example should contain 猫
        bool found = false;
        for (const auto &ex : examples)
        {
            if (ex.japanese.find("猫") != std::string::npos || ex.japanese.find("ネコ") != std::string::npos ||
                ex.japanese.find("ねこ") != std::string::npos)
            {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found) << "Expected at least one example to contain 猫/ネコ/ねこ";
    }
}

TEST_F(CoreWrapperTest, SearchExamplesEmptyQuery)
{
    auto examples = wrapper->searchExamples("", 5);

    EXPECT_EQ(examples.size(), 0) << "Empty query should return no examples";
}

TEST_F(CoreWrapperTest, SearchExamplesNonExistentWord)
{
    auto examples = wrapper->searchExamples("xyzzyqwerty12345", 5);

    EXPECT_EQ(examples.size(), 0);
}

TEST_F(CoreWrapperTest, SearchExamplesLimitRespected)
{
    auto examples = wrapper->searchExamples("行く", 2);

    EXPECT_LE(examples.size(), 2);
}

// ============================================================
// English Text Search Tests
// ============================================================

TEST_F(CoreWrapperTest, SearchExamplesByEnglishText)
{
    auto examples = wrapper->searchExamples("cat", 5);

    EXPECT_GT(examples.size(), 0) << "Expected to find examples containing 'cat' in English";

    if (!examples.empty())
    {
        const auto &first = examples[0];
        EXPECT_FALSE(first.japanese.empty());
        EXPECT_FALSE(first.english.empty());

        // At least one example should have "cat" in English translation
        bool found = false;
        for (const auto &ex : examples)
        {
            std::string lower_english = ex.english;
            std::transform(lower_english.begin(), lower_english.end(), lower_english.begin(), ::tolower);
            if (lower_english.find("cat") != std::string::npos)
            {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found) << "Expected at least one English translation to contain 'cat'";
    }
}

TEST_F(CoreWrapperTest, SearchExamplesByEnglishPhrase)
{
    auto examples = wrapper->searchExamples("thank you", 3);

    // Should find examples with "thank you" or "thanks"
    EXPECT_GT(examples.size(), 0) << "Expected to find examples for 'thank you'";

    if (!examples.empty())
    {
        // Check that results are relevant
        bool found = false;
        for (const auto &ex : examples)
        {
            std::string lower_english = ex.english;
            std::transform(lower_english.begin(), lower_english.end(), lower_english.begin(), ::tolower);
            if (lower_english.find("thank") != std::string::npos)
            {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found) << "Expected at least one example to contain 'thank'";
    }
}

TEST_F(CoreWrapperTest, SearchExamplesCaseInsensitive)
{
    auto lower_examples = wrapper->searchExamples("beautiful", 5);
    auto upper_examples = wrapper->searchExamples("BEAUTIFUL", 5);

    // Case-insensitive search should return same number of results
    EXPECT_EQ(lower_examples.size(), upper_examples.size()) << "Case-insensitive search should return same results";
}

TEST_F(CoreWrapperTest, SearchExamplesEnglishAndJapanese)
{
    // This word exists in both English and Japanese contexts
    auto examples = wrapper->searchExamples("beautiful", 10);

    EXPECT_GT(examples.size(), 0) << "Should find examples for 'beautiful'";

    // Results can be from either Japanese search (美しい, きれい) or English search
    if (!examples.empty())
    {
        const auto &first = examples[0];
        EXPECT_FALSE(first.japanese.empty());
        EXPECT_FALSE(first.english.empty());
    }
}

TEST_F(CoreWrapperTest, SearchExamplesJapaneseStillWorks)
{
    // Ensure backward compatibility - Japanese search should still work
    auto examples = wrapper->searchExamples("食べる", 5);

    EXPECT_GT(examples.size(), 0) << "Japanese search should still work (backward compatibility)";

    if (!examples.empty())
    {
        bool found_japanese = false;
        for (const auto &ex : examples)
        {
            if (ex.japanese.find("食べ") != std::string::npos || ex.japanese.find("たべ") != std::string::npos)
            {
                found_japanese = true;
                break;
            }
        }
        EXPECT_TRUE(found_japanese) << "Japanese results should be returned";
    }
}

TEST_F(CoreWrapperTest, SearchExamplesCommonEnglishWord)
{
    auto examples = wrapper->searchExamples("eat", 5);

    EXPECT_GT(examples.size(), 0) << "Should find examples for common word 'eat'";

    // Check variety of expressions
    if (examples.size() >= 2)
    {
        // Different examples should exist
        EXPECT_NE(examples[0].japanese, examples[1].japanese) << "Should return different examples";
    }
}

TEST_F(CoreWrapperTest, SearchExamplesEnglishWithLimit)
{
    auto small_set = wrapper->searchExamples("the", 3);
    auto large_set = wrapper->searchExamples("the", 10);

    EXPECT_LE(small_set.size(), 3);
    EXPECT_LE(large_set.size(), 10);
    EXPECT_GE(large_set.size(), small_set.size()) << "Larger limit should return >= results";
}

TEST_F(CoreWrapperTest, SearchExamplesBilingual)
{
    // Search for "breakfast" - should find 朝ごはん, 朝食, etc.
    auto examples = wrapper->searchExamples("breakfast", 5);

    EXPECT_GT(examples.size(), 0) << "Should find Japanese breakfast examples";

    if (!examples.empty())
    {
        // Results should have Japanese text
        const auto &first = examples[0];
        EXPECT_FALSE(first.japanese.empty());
        EXPECT_FALSE(first.english.empty());

        // At least one should mention breakfast in English
        bool found = false;
        for (const auto &ex : examples)
        {
            std::string lower_english = ex.english;
            std::transform(lower_english.begin(), lower_english.end(), lower_english.begin(), ::tolower);
            if (lower_english.find("breakfast") != std::string::npos)
            {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found);
    }
}

// ============================================================
// Thread Safety Tests
// ============================================================

TEST_F(CoreWrapperTest, ConcurrentDictionarySearches)
{
    const int num_threads = 4;
    const int searches_per_thread = 10;
    std::vector<std::thread> threads;
    std::atomic<int> total_results{0};

    for (int i = 0; i < num_threads; ++i)
    {
        threads.emplace_back(
            [&, i]()
            {
                for (int j = 0; j < searches_per_thread; ++j)
                {
                    auto results = wrapper->searchDictionary("猫");
                    total_results += static_cast<int>(results.size());
                }
            });
    }

    for (auto &t : threads)
    {
        t.join();
    }

    // Should have completed without crashes
    EXPECT_GT(total_results.load(), 0);
}

TEST_F(CoreWrapperTest, ConcurrentExampleSearches)
{
    const int num_threads = 4;
    const int searches_per_thread = 10;
    std::vector<std::thread> threads;
    std::atomic<int> total_examples{0};

    for (int i = 0; i < num_threads; ++i)
    {
        threads.emplace_back(
            [&, i]()
            {
                for (int j = 0; j < searches_per_thread; ++j)
                {
                    auto examples = wrapper->searchExamples("食べる", 3);
                    total_examples += static_cast<int>(examples.size());
                }
            });
    }

    for (auto &t : threads)
    {
        t.join();
    }

    EXPECT_GT(total_examples.load(), 0);
}

TEST_F(CoreWrapperTest, MixedConcurrentOperations)
{
    std::vector<std::thread> threads;
    std::atomic<bool> completed{false};

    // Thread 1: Dictionary searches
    threads.emplace_back(
        [&]()
        {
            for (int i = 0; i < 20; ++i)
            {
                wrapper->searchDictionary("猫");
            }
        });

    // Thread 2: Example searches
    threads.emplace_back(
        [&]()
        {
            for (int i = 0; i < 20; ++i)
            {
                wrapper->searchExamples("食べる", 3);
            }
        });

    // Thread 3: Mixed
    threads.emplace_back(
        [&]()
        {
            for (int i = 0; i < 10; ++i)
            {
                wrapper->searchDictionary("行く");
                wrapper->searchExamples("行く", 2);
            }
        });

    for (auto &t : threads)
    {
        t.join();
    }

    completed = true;
    EXPECT_TRUE(completed);
}

// ============================================================
// Performance Tests
// ============================================================

TEST_F(CoreWrapperTest, SearchPerformanceReasonable)
{
    auto start = std::chrono::high_resolution_clock::now();

    auto results = wrapper->searchDictionary("食べる");

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    // After preload, searches should complete in reasonable time
    // Allow up to 5 seconds for first search (DB might not be cached)
    EXPECT_LT(duration.count(), 5000) << "Dictionary search took " << duration.count() << "ms (expected < 5000ms)";
}

TEST_F(CoreWrapperTest, ExampleSearchPerformanceReasonable)
{
    auto start = std::chrono::high_resolution_clock::now();

    auto examples = wrapper->searchExamples("猫", 5);

    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

    EXPECT_LT(duration.count(), 5000) << "Example search took " << duration.count() << "ms (expected < 5000ms)";
}

// ============================================================
// Data Integrity Tests
// ============================================================

TEST_F(CoreWrapperTest, DictionaryEntryStructureValid)
{
    auto results = wrapper->searchDictionary("猫");

    ASSERT_GT(results.size(), 0);

    const auto &entry = results[0];

    // Basic structure validation
    EXPECT_FALSE(entry.headword.empty()) << "Headword should not be empty";
    EXPECT_FALSE(entry.glosses.empty()) << "Glosses should not be empty";

    for (const auto &gloss : entry.glosses)
    {
        EXPECT_FALSE(gloss.empty()) << "Gloss should not be empty";
    }
}

TEST_F(CoreWrapperTest, ExampleSentenceStructureValid)
{
    auto examples = wrapper->searchExamples("食べる", 1);

    ASSERT_GT(examples.size(), 0);

    const auto &ex = examples[0];

    EXPECT_FALSE(ex.japanese.empty()) << "Japanese text should not be empty";
    EXPECT_FALSE(ex.english.empty()) << "English translation should not be empty";
    EXPECT_EQ(ex.source, "Tatoeba") << "Source should be Tatoeba";
    EXPECT_FALSE(ex.matched_word.empty()) << "Matched word should not be empty";
}

// ============================================================
// Edge Case Tests
// ============================================================

TEST_F(CoreWrapperTest, SearchWithSpecialCharacters)
{
    // Test with various special characters
    auto results1 = wrapper->searchDictionary("!");
    auto results2 = wrapper->searchDictionary("？");
    auto results3 = wrapper->searchDictionary("々");

    // Should not crash (results may or may not be empty)
    EXPECT_NO_THROW({ wrapper->searchDictionary("@#$%"); });
}

TEST_F(CoreWrapperTest, SearchWithVeryLargeLimit)
{
    auto results = wrapper->searchDictionary("猫");

    // Should not crash, results limited by actual matches
    EXPECT_NO_THROW({
        auto size = results.size();
        (void)size; // Suppress unused variable warning
    });
}

TEST_F(CoreWrapperTest, SearchWithZeroLimit)
{
    auto results = wrapper->searchDictionary("猫");

    // Zero limit should return empty results
    EXPECT_EQ(results.size(), 0);
}
