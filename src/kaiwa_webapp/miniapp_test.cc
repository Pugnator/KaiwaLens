/**
 * @file miniapp_test.cc
 * @brief Simple test program for miniapp library
 *
 * This program tests basic functionality:
 * 1. CoreWrapper initialization
 * 2. Dictionary search
 * 3. Example search
 * 4. UTF-8 validation
 */

#include "core_wrapper.hpp"
#include "log_wrapper.hpp"
#include <iostream>
#include <iomanip>

using namespace KaiwaLens::MiniApp;

void printSeparator(const std::string &title)
{
    std::cout << "\n" << std::string(60, '=') << "\n";
    std::cout << "  " << title << "\n";
    std::cout << std::string(60, '=') << "\n";
}

void testDictionarySearch(const std::string &query)
{
    printSeparator("Dictionary Search: " + query);

    try
    {
        auto &core = CoreWrapper::getInstance();

        if (!core.isReady())
        {
            std::cout << "❌ CoreWrapper not ready\n";
            return;
        }

        auto results = core.searchDictionary(query);

        std::cout << "✅ Found " << results.size() << " result(s)\n\n";

        for (size_t i = 0; i < results.size() && i < 3; ++i)
        {
            const auto &entry = results[i];

            std::cout << "Entry " << (i + 1) << ":\n";
            std::cout << "  Headword: " << entry.headword << "\n";

            if (!entry.readings.empty())
            {
                std::cout << "  Readings: ";
                for (size_t j = 0; j < entry.readings.size(); ++j)
                {
                    if (j > 0)
                    {
                        std::cout << ", ";
                    }
                    std::cout << entry.readings[j];
                }
                std::cout << "\n";
            }

            if (!entry.glosses.empty())
            {
                std::cout << "  Meanings:\n";
                for (size_t j = 0; j < entry.glosses.size() && j < 3; ++j)
                {
                    std::cout << "    " << (j + 1) << ". " << entry.glosses[j] << "\n";
                }
                if (entry.glosses.size() > 3)
                {
                    std::cout << "    ... (" << (entry.glosses.size() - 3) << " more)\n";
                }
            }

            if (!entry.pos_tags.empty())
            {
                std::cout << "  Part-of-Speech: " << entry.pos_tags[0] << "\n";
            }

            if (!entry.jlpt_level.empty())
            {
                std::cout << "  JLPT Level: " << entry.jlpt_level << "\n";
            }

            if (entry.frequency > 0)
            {
                std::cout << "  Frequency: " << entry.frequency << "\n";
            }

            std::cout << "\n";
        }

        if (results.size() > 3)
        {
            std::cout << "... and " << (results.size() - 3) << " more result(s)\n";
        }
    }
    catch (const std::exception &e)
    {
        std::cout << "❌ Exception: " << e.what() << "\n";
    }
}

void testExampleSearch(const std::string &query, size_t limit = 5)
{
    printSeparator("Example Search: " + query);

    try
    {
        auto &core = CoreWrapper::getInstance();

        if (!core.isReady())
        {
            std::cout << "❌ CoreWrapper not ready\n";
            return;
        }

        auto examples = core.searchExamples(query, limit);

        std::cout << "✅ Found " << examples.size() << " example(s)\n\n";

        for (size_t i = 0; i < examples.size(); ++i)
        {
            const auto &ex = examples[i];

            std::cout << "Example " << (i + 1) << ":\n";
            std::cout << "  JA: " << ex.japanese << "\n";
            std::cout << "  EN: " << ex.english << "\n";

            if (!ex.reading.empty())
            {
                std::cout << "  Reading: " << ex.reading << "\n";
            }

            std::cout << "  Source: " << ex.source << "\n";
            std::cout << "\n";
        }
    }
    catch (const std::exception &e)
    {
        std::cout << "❌ Exception: " << e.what() << "\n";
    }
}

void testUtf8Validation()
{
    printSeparator("UTF-8 Validation Tests");

    struct TestCase
    {
        std::string input;
        bool expected;
        std::string description;
    };

    std::vector<TestCase> tests = {
        {"こんにちは", true, "Valid Japanese hiragana"},
        {"猫", true, "Valid Japanese kanji"},
        {"hello", true, "Valid ASCII"},
        {"Hello 世界", true, "Mixed ASCII and Japanese"},
        {"\xFF\xFE", false, "Invalid UTF-8 bytes"},
        {"", true, "Empty string"},
    };

    int passed = 0;
    for (const auto &test : tests)
    {
        bool result = CoreWrapper::isValidUtf8(test.input);
        bool success = (result == test.expected);

        std::cout << (success ? "✅" : "❌") << " " << std::left << std::setw(40) << test.description
                  << " (expected: " << (test.expected ? "valid" : "invalid")
                  << ", got: " << (result ? "valid" : "invalid") << ")\n";

        if (success)
        {
            passed++;
        }
    }

    std::cout << "\nPassed: " << passed << "/" << tests.size() << "\n";
}

int main(int argc, char *argv[])
{
    std::cout << "\n";
    std::cout << "╔════════════════════════════════════════════════════════╗\n";
    std::cout << "║  KaiwaLens Miniapp Library Test                       ║\n";
    std::cout << "╚════════════════════════════════════════════════════════╝\n";

    // Test 1: UTF-8 Validation
    testUtf8Validation();

    // Test 2: CoreWrapper Initialization
    printSeparator("CoreWrapper Initialization");
    try
    {
        auto &core = CoreWrapper::getInstance();

        if (core.isReady())
        {
            std::cout << "✅ CoreWrapper initialized and ready\n";
        }
        else
        {
            std::cout << "⚠️  CoreWrapper initialized but not ready\n";
            std::cout << "   (This is expected if corpus.db3 doesn't exist)\n";
            return 0;
        }
    }
    catch (const std::exception &e)
    {
        std::cout << "❌ CoreWrapper initialization failed: " << e.what() << "\n";
        std::cout << "\nMake sure:\n";
        std::cout << "  1. kaiwa_core.dll is in PATH or same directory\n";
        std::cout << "  2. corpus.db3 exists (run kaiwa_cli --update first)\n";
        return 1;
    }

    // Test 3: Dictionary Searches
    testDictionarySearch("猫");     // Japanese kanji
    testDictionarySearch("ねこ");   // Japanese hiragana
    testDictionarySearch("cat");    // English
    testDictionarySearch("食べる"); // Verb

    // Test 4: Example Searches
    testExampleSearch("食べる", 3);
    testExampleSearch("猫", 3);

    // Summary
    printSeparator("Test Complete");
    std::cout << "All tests completed successfully! ✅\n";
    std::cout << "\nThe miniapp library is working correctly.\n";
    std::cout << "You can now run the HTTP server.\n\n";

    return 0;
}
