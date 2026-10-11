/**
 * @file tst_word_analyzer.cc
 * @brief Unit tests for WordAnalyzer class (User Story 1: Basic Word Analysis)
 *
 * Tests POS detection and dictionary form extraction using TDD approach.
 * These tests are written FIRST and should FAIL until T015-T017 are implemented.
 */

#include <cstdint>
#include <gtest/gtest.h>
#include "nihongo/grammar/word_analyzer.hh"
#include "nihongo/grammar/parts_of_speech.hh"
#include "nihongo/grammar/adjective.hh"
#include "dicts/dict_mgmt.hh"

#include <string>
#include <fstream>
#include <sstream>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <iostream>
#include <limits>
#include <numeric>
#include "../dict_requirements.hh"

namespace
{
using Grammar::WordAnalysisResult;
using Grammar::WordAnalyzer;

/**
 * @brief Test fixture for WordAnalyzer tests
 *
 * Provides a fresh WordAnalyzer instance for each test case.
 */
class WordAnalyzerTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        // Declare the data we need; never rebuild the user's corpus (#288).
        // This suite used to force-update on a false-empty reading, which is how
        // a killed test process turned into a full dictionary re-download.
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::UniDic);
        // Fresh analyzer for each test
        analyzer = std::make_unique<WordAnalyzer>();
    }

    void TearDown() override
    {
        analyzer.reset();
    }

    std::unique_ptr<WordAnalyzer> analyzer;
};

// Exercise the real Lua facade: a missing/wrongly typed export must not
// silently reject all dictionary classes after the language-boundary move.
TEST_F(WordAnalyzerTest, LuaPosPolicyCrossesTheBridge)
{
    namespace Pos = Grammar::PartsOfSpeech;
    EXPECT_TRUE(Pos::compatible(0, "Ichidan verb"));
    EXPECT_FALSE(Pos::compatible(0, "Godan verb"));
    EXPECT_EQ(Pos::jmdictScore(2, "Irregular verb"), 340);
    EXPECT_EQ(Pos::jmdictPriority("Particle"), 5);
    EXPECT_EQ(Pos::candidateLabel(2), "Irregular verb");
    EXPECT_EQ(Pos::suruCandidate("食べる"), "");
    EXPECT_EQ(Pos::suruCandidate("した"), "する");
    EXPECT_TRUE(Pos::suruNoun("noun or participle which takes the aux. verb suru"));
    EXPECT_FALSE(Pos::suruNoun("noun (common) (futsuumeishi)"));
    EXPECT_EQ(Pos::unidicLemma(3, "word", "", "lemma-detail"), "lemma");
}

void trimInPlace(std::string &value)
{
    auto notSpace = [](uint8_t ch) { return !std::isspace(ch); };

    value.erase(value.begin(), std::find_if(value.begin(), value.end(), notSpace));
    value.erase(std::find_if(value.rbegin(), value.rend(), notSpace).base(), value.end());
}

// ============================================================================
// User Story 1: Basic Word Analysis Tests (TDD - Write FIRST)
// ============================================================================

/**
 * @test T011: Identify Ichidan verb
 *
 * Input: 食べる (taberu, "to eat")
 * Expected:
 * - POS: "Ichidan verb"
 * - Dictionary form: "食べる"
 * - Input preserved: "食べる"
 *
 * This test should FAIL until T015 (POS detection) is implemented.
 */
TEST_F(WordAnalyzerTest, IdentifyIchidanVerb)
{
    const std::string input = "食べる";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify input is preserved
    EXPECT_EQ(result.input, input) << "Input word should be preserved in result";

    // Verify POS identification
    EXPECT_EQ(result.pos, "Ichidan verb") << "Expected Ichidan verb classification for 食べる";

    // Verify dictionary form extraction
    EXPECT_EQ(result.dictionary_form, "食べる") << "Dictionary form should be 食べる (already in dictionary form)";

    // Result should have valid data
    EXPECT_FALSE(result.pos.empty()) << "POS should not be empty";
    EXPECT_FALSE(result.dictionary_form.empty()) << "Dictionary form should not be empty";
}

/**
 * @test T012: Identify Godan verb
 *
 * Input: 行く (iku, "to go")
 * Expected:
 * - POS: "Godan verb"
 * - Dictionary form: "行く"
 *
 * This test should FAIL until T015 (POS detection) is implemented.
 */
TEST_F(WordAnalyzerTest, IdentifyGodanVerb)
{
    const std::string input = "行く";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify input is preserved
    EXPECT_EQ(result.input, input);

    // Verify POS identification
    EXPECT_EQ(result.pos, "Godan verb") << "Expected Godan verb classification for 行く";

    // Verify dictionary form extraction
    EXPECT_EQ(result.dictionary_form, "行く") << "Dictionary form should be 行く (already in dictionary form)";

    // Result should have valid data
    EXPECT_FALSE(result.pos.empty());
    EXPECT_FALSE(result.dictionary_form.empty());
}

/**
 * @test T013: Identify noun
 *
 * Input: 本 (hon, "book")
 * Expected:
 * - POS: "Noun"
 * - Dictionary form: "本"
 * - Conjugation table: Empty (nouns don't conjugate)
 * - Note: Should mention nouns don't conjugate
 *
 * This test should FAIL until T015 (POS detection) is implemented.
 */
TEST_F(WordAnalyzerTest, IdentifyNoun)
{
    const std::string input = "本";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify input is preserved
    EXPECT_EQ(result.input, input);

    // Verify POS identification
    EXPECT_EQ(result.pos, "Noun") << "Expected Noun classification for 本";

    // Verify dictionary form extraction
    EXPECT_EQ(result.dictionary_form, "本") << "Dictionary form should be 本 (nouns don't change)";

    // Nouns don't conjugate - conjugation table should be empty
    EXPECT_TRUE(result.conjugation_table.empty()) << "Conjugation table should be empty for nouns";

    // Should have a note explaining nouns don't conjugate
    EXPECT_FALSE(result.note.empty()) << "Note should explain that nouns don't conjugate";
}

/**
 * @test T014: Handle unknown word
 *
 * Input: "xyzabc" (nonsense word)
 * Expected:
 * - POS: "Unknown"
 * - Note: Should contain message about unable to determine POS
 *
 * This test should FAIL until T015 (POS detection) is implemented.
 */
TEST_F(WordAnalyzerTest, HandleUnknownWord)
{
    const std::string input = "xyzabc";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify input is preserved
    EXPECT_EQ(result.input, input);

    // Verify unknown POS
    EXPECT_EQ(result.pos, "Unknown") << "Expected Unknown classification for nonsense word";

    // Should have a note explaining why analysis failed
    EXPECT_FALSE(result.note.empty()) << "Note should explain inability to determine part of speech";

    // Note should contain meaningful message
    EXPECT_TRUE(result.note.find("Unable to determine") != std::string::npos ||
                result.note.find("unknown") != std::string::npos ||
                result.note.find("not recognized") != std::string::npos)
        << "Note should contain explanation: " << result.note;
}

/**
 * @test Additional test: Empty input validation
 *
 * Input: "" (empty string)
 * Expected:
 * - Should handle gracefully without crashing
 * - POS: "Unknown"
 * - Note: Should mention empty input
 *
 * This validates T017 (input validation).
 */
TEST_F(WordAnalyzerTest, HandleEmptyInput)
{
    const std::string input = "";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify input is preserved (even if empty)
    EXPECT_EQ(result.input, input);

    // Should classify as unknown
    EXPECT_EQ(result.pos, "Unknown") << "Empty input should result in Unknown POS";

    // Should have a note explaining the issue
    EXPECT_FALSE(result.note.empty()) << "Note should explain empty input";

    // Dictionary form should be empty
    EXPECT_TRUE(result.dictionary_form.empty()) << "Dictionary form should be empty for empty input";
}

/**
 * @test Additional test: Conjugated ichidan verb
 *
 * Input: 食べた (tabeta, "ate" - past tense of 食べる)
 * Expected:
 * - POS: "Ichidan verb"
 * - Dictionary form: "食べる" (NOT "食べた")
 *
 * This validates T016 (handle conjugated verbs).
 */
TEST_F(WordAnalyzerTest, HandleConjugatedIchidanVerb)
{
    const std::string input = "食べた";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify input is preserved
    EXPECT_EQ(result.input, input);

    // Should still identify as Ichidan verb
    EXPECT_EQ(result.pos, "Ichidan verb") << "Should identify 食べた as Ichidan verb";

    // Should extract dictionary form (食べる, not 食べた)
    EXPECT_EQ(result.dictionary_form, "食べる") << "Dictionary form should be 食べる (base form of 食べた)";
}

/**
 * @test Additional test: Conjugated godan verb
 *
 * Input: 行った (itta, "went" - past tense of 行く)
 * Expected:
 * - POS: "Godan verb"
 * - Dictionary form: "行く" (NOT "行った")
 *
 * This validates T016 (handle conjugated verbs).
 */
TEST_F(WordAnalyzerTest, HandleConjugatedGodanVerb)
{
    const std::string input = "行った";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify input is preserved
    EXPECT_EQ(result.input, input);

    // Should still identify as Godan verb
    EXPECT_EQ(result.pos, "Godan verb") << "Should identify 行った as Godan verb";

    // Should extract dictionary form (行く, not 行った)
    EXPECT_EQ(result.dictionary_form, "行く") << "Dictionary form should be 行く (base form of 行った)";
}

/**
 * @test T020: Detect plain past conjugation for ichidan verbs
 *
 * Input: 食べた (tabeta, ate)
 * Expected conjugation metadata populated with past/plain/positive attributes.
 */
TEST_F(WordAnalyzerTest, DetectPlainPast)
{
    const std::string input = "食べた";
    WordAnalysisResult result = analyzer->analyze(input);

    ASSERT_TRUE(result.conjugation.has_value()) << "Conjugation info should be present for 食べた";

    EXPECT_EQ(result.conjugation->tense, "past");
    EXPECT_EQ(result.conjugation->polarity, "positive");
    EXPECT_EQ(result.conjugation->formality, "plain");
    EXPECT_EQ(result.conjugation->form_type, "plain past");
}

/**
 * @test T021: Detect polite present conjugation for ichidan verbs
 */
TEST_F(WordAnalyzerTest, DetectPolitePresent)
{
    const std::string input = "食べます";
    WordAnalysisResult result = analyzer->analyze(input);

    ASSERT_TRUE(result.conjugation.has_value()) << "Conjugation info should be present for 食べます";

    EXPECT_EQ(result.conjugation->tense, "present");
    EXPECT_EQ(result.conjugation->polarity, "positive");
    EXPECT_EQ(result.conjugation->formality, "polite");
    EXPECT_EQ(result.conjugation->form_type, "polite present");
}

/**
 * @test T022: Detect te-form conjugation
 */
TEST_F(WordAnalyzerTest, DetectTeForm)
{
    const std::string input = "食べて";
    WordAnalysisResult result = analyzer->analyze(input);

    ASSERT_TRUE(result.conjugation.has_value()) << "Conjugation info should be present for 食べて";

    EXPECT_EQ(result.conjugation->tense, "present");
    EXPECT_EQ(result.conjugation->polarity, "positive");
    EXPECT_EQ(result.conjugation->formality, "plain");
    EXPECT_EQ(result.conjugation->form_type, "te-form");
}

/**
 * @test T023: Detect plain past negative conjugation
 */
TEST_F(WordAnalyzerTest, DetectNegative)
{
    const std::string input = "食べなかった";
    WordAnalysisResult result = analyzer->analyze(input);

    ASSERT_TRUE(result.conjugation.has_value()) << "Conjugation info should be present for 食べなかった";

    EXPECT_EQ(result.conjugation->tense, "past");
    EXPECT_EQ(result.conjugation->polarity, "negative");
    EXPECT_EQ(result.conjugation->formality, "plain");
    EXPECT_EQ(result.conjugation->form_type, "plain past negative");
}

/**
 * @test T024: Detect adjective conjugation metadata
 */
TEST_F(WordAnalyzerTest, DetectAdjectiveConjugation)
{
    const std::string input = "楽しかった";
    WordAnalysisResult result = analyzer->analyze(input);

    EXPECT_EQ(result.pos, "I-adjective") << "POS should remain I-adjective for 楽しかった";

    EXPECT_EQ(result.dictionary_form, "楽しい") << "Dictionary form should resolve to 楽しい";

    ASSERT_TRUE(result.conjugation.has_value()) << "Conjugation info should be present for 楽しかった";

    EXPECT_EQ(result.conjugation->tense, "past");
    EXPECT_EQ(result.conjugation->polarity, "positive");
    EXPECT_EQ(result.conjugation->formality, "plain");
    EXPECT_EQ(result.conjugation->form_type, "plain past");
}

// ============================================================================
// User Story 3: Conjugation Table Generation Tests (Phase 5)
// ============================================================================

/**
 * @test T031: Generate conjugation table for ichidan verb
 *
 * Input: 食べる (dictionary form ichidan verb)
 * Expected: Table with at least 8 conjugation forms
 * - dictionary form, polite present, plain past, te-form
 * - potential, passive, causative, plain negative
 *
 * This test should FAIL until conjugation table generation is implemented.
 */
TEST_F(WordAnalyzerTest, ConjugationTableForIchidanVerb)
{
    const std::string input = "食べる";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify basic analysis works
    EXPECT_EQ(result.pos, "Ichidan verb");
    EXPECT_EQ(result.dictionary_form, "食べる");

    // Conjugation table should be populated
    EXPECT_FALSE(result.conjugation_table.empty()) << "Conjugation table should not be empty for ichidan verb";

    // Should have at least 8 forms
    EXPECT_GE(result.conjugation_table.size(), 8) << "Conjugation table should contain at least 8 forms";

    // Helper to find a form in the table
    auto findForm = [&](const std::string &label) -> std::optional<std::string>
    {
        for (const auto &form : result.conjugation_table)
        {
            if (form.form_label == label)
            {
                return form.conjugation;
            }
        }
        return std::nullopt;
    };

    // Verify specific conjugations exist and are correct
    auto dictionaryForm = findForm("dictionary form");
    ASSERT_TRUE(dictionaryForm.has_value()) << "Should have 'dictionary form' entry";
    EXPECT_EQ(*dictionaryForm, "食べる");

    auto politePresent = findForm("polite present");
    ASSERT_TRUE(politePresent.has_value()) << "Should have 'polite present' entry";
    EXPECT_EQ(*politePresent, "食べます");

    auto plainPast = findForm("plain past");
    ASSERT_TRUE(plainPast.has_value()) << "Should have 'plain past' entry";
    EXPECT_EQ(*plainPast, "食べた");

    auto teForm = findForm("te-form");
    ASSERT_TRUE(teForm.has_value()) << "Should have 'te-form' entry";
    EXPECT_EQ(*teForm, "食べて");

    auto potential = findForm("potential");
    ASSERT_TRUE(potential.has_value()) << "Should have 'potential' entry";
    EXPECT_EQ(*potential, "食べられる");

    auto passive = findForm("passive");
    ASSERT_TRUE(passive.has_value()) << "Should have 'passive' entry";
    EXPECT_EQ(*passive, "食べられる");

    auto causative = findForm("causative");
    ASSERT_TRUE(causative.has_value()) << "Should have 'causative' entry";
    EXPECT_EQ(*causative, "食べさせる");

    auto plainNegative = findForm("plain negative");
    ASSERT_TRUE(plainNegative.has_value()) << "Should have 'plain negative' entry";
    EXPECT_EQ(*plainNegative, "食べない");
}

/**
 * @test T032: Generate conjugation table for godan verb
 *
 * Input: 行く (iku, to go - godan verb)
 * Expected: Table with at least 8 conjugation forms
 * - dictionary form, plain past, te-form, potential, etc.
 *
 * This test should FAIL until conjugation table generation is implemented.
 */
TEST_F(WordAnalyzerTest, ConjugationTableForGodanVerb)
{
    const std::string input = "行く";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify basic analysis works
    EXPECT_EQ(result.pos, "Godan verb");
    EXPECT_EQ(result.dictionary_form, "行く");

    // Conjugation table should be populated
    EXPECT_FALSE(result.conjugation_table.empty()) << "Conjugation table should not be empty for godan verb";

    // Should have at least 8 forms
    EXPECT_GE(result.conjugation_table.size(), 8) << "Conjugation table should contain at least 8 forms";

    // Helper to find a form in the table
    auto findForm = [&](const std::string &label) -> std::optional<std::string>
    {
        for (const auto &form : result.conjugation_table)
        {
            if (form.form_label == label)
            {
                return form.conjugation;
            }
        }
        return std::nullopt;
    };

    // Verify specific conjugations exist and are correct
    auto dictionaryForm = findForm("dictionary form");
    ASSERT_TRUE(dictionaryForm.has_value()) << "Should have 'dictionary form' entry";
    EXPECT_EQ(*dictionaryForm, "行く");

    auto plainPast = findForm("plain past");
    ASSERT_TRUE(plainPast.has_value()) << "Should have 'plain past' entry";
    EXPECT_EQ(*plainPast, "行った");

    auto teForm = findForm("te-form");
    ASSERT_TRUE(teForm.has_value()) << "Should have 'te-form' entry";
    EXPECT_EQ(*teForm, "行って");

    auto potential = findForm("potential");
    ASSERT_TRUE(potential.has_value()) << "Should have 'potential' entry";
    EXPECT_EQ(*potential, "行ける");

    auto politePresent = findForm("polite present");
    ASSERT_TRUE(politePresent.has_value()) << "Should have 'polite present' entry";
    EXPECT_EQ(*politePresent, "行きます");

    auto plainNegative = findForm("plain negative");
    ASSERT_TRUE(plainNegative.has_value()) << "Should have 'plain negative' entry";
    EXPECT_EQ(*plainNegative, "行かない");

    auto passive = findForm("passive");
    ASSERT_TRUE(passive.has_value()) << "Should have 'passive' entry";
    EXPECT_EQ(*passive, "行かれる");

    auto causative = findForm("causative");
    ASSERT_TRUE(causative.has_value()) << "Should have 'causative' entry";
    EXPECT_EQ(*causative, "行かせる");
}

/**
 * @test T033: Generate conjugation table for i-adjective
 *
 * Input: 楽しい (tanoshii, fun - i-adjective)
 * Expected: Table with at least 5 conjugation forms
 * - present, past, negative, past negative, adverbial
 *
 * This test should FAIL until conjugation table generation is implemented.
 */
TEST_F(WordAnalyzerTest, ConjugationTableForAdjective)
{
    const std::string input = "楽しい";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify basic analysis works
    EXPECT_EQ(result.pos, "I-adjective");
    EXPECT_EQ(result.dictionary_form, "楽しい");

    // Conjugation table should be populated
    EXPECT_FALSE(result.conjugation_table.empty()) << "Conjugation table should not be empty for i-adjective";

    // Should have at least 5 forms
    EXPECT_GE(result.conjugation_table.size(), 5) << "Conjugation table should contain at least 5 forms";

    // Helper to find a form in the table
    auto findForm = [&](const std::string &label) -> std::optional<std::string>
    {
        for (const auto &form : result.conjugation_table)
        {
            if (form.form_label == label)
            {
                return form.conjugation;
            }
        }
        return std::nullopt;
    };

    // Verify specific conjugations exist and are correct
    auto present = findForm("present");
    ASSERT_TRUE(present.has_value()) << "Should have 'present' entry";
    EXPECT_EQ(*present, "楽しい");

    auto past = findForm("past");
    ASSERT_TRUE(past.has_value()) << "Should have 'past' entry";
    EXPECT_EQ(*past, "楽しかった");

    auto negative = findForm("negative");
    ASSERT_TRUE(negative.has_value()) << "Should have 'negative' entry";
    EXPECT_EQ(*negative, "楽しくない");

    auto pastNegative = findForm("past negative");
    ASSERT_TRUE(pastNegative.has_value()) << "Should have 'past negative' entry";
    EXPECT_EQ(*pastNegative, "楽しくなかった");

    auto adverbial = findForm("adverbial");
    ASSERT_TRUE(adverbial.has_value()) << "Should have 'adverbial' entry";
    EXPECT_EQ(*adverbial, "楽しく");
}

/**
 * @test T034: Verify nouns do not have conjugation tables
 *
 * Input: 本 (hon, book - noun)
 * Expected: Empty conjugation_table
 *
 * This test verifies that nouns are handled correctly and don't attempt
 * to generate conjugation forms.
 */
TEST_F(WordAnalyzerTest, NoConjugationTableForNoun)
{
    const std::string input = "本";
    WordAnalysisResult result = analyzer->analyze(input);

    // Verify basic analysis works
    EXPECT_EQ(result.pos, "Noun");
    EXPECT_EQ(result.dictionary_form, "本");

    // Conjugation table should be empty for nouns
    EXPECT_TRUE(result.conjugation_table.empty()) << "Conjugation table should be empty for nouns";

    // Note field should indicate why (optional but helpful)
    // This may already pass from US1 implementation
}

TEST_F(WordAnalyzerTest, RegressionAgainstCsvDataset)
{
    namespace fs = std::filesystem;
    auto dataPath = fs::path(__FILE__).parent_path() / ".." / ".." / "data" / "word_info_test_words.csv";
    dataPath = fs::absolute(dataPath);

    std::ifstream stream(dataPath);
    ASSERT_TRUE(stream.is_open()) << "Failed to open regression dataset: " << dataPath.string();

    std::size_t total = 0;
    std::size_t posMatches = 0;
    std::size_t dictMatches = 0;
    std::size_t fullMatches = 0;
    std::vector<std::string> posFailures;
    std::vector<std::string> dictFailures;

    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(stream, line))
    {
        ++lineNumber;
        std::string trimmed = line;
        trimInPlace(trimmed);
        if (trimmed.empty() || trimmed.front() == '#')
        {
            continue;
        }

        std::vector<std::string> columns;
        std::stringstream ss(line);
        std::string cell;
        while (std::getline(ss, cell, ','))
        {
            trimInPlace(cell);
            columns.push_back(cell);
        }

        if (columns.size() < 3)
        {
            continue;
        }

        const std::string &word = columns[0];
        const std::string &expectedPos = columns[1];
        const std::string &expectedDictForm = columns[2];

        auto result = analyzer->analyze(word);

        ++total;

        const bool posMatch = result.pos == expectedPos;
        const bool dictMatch = result.dictionary_form == expectedDictForm;
        const std::string where = "line " + std::to_string(lineNumber) + ": ";

        if (posMatch)
        {
            ++posMatches;
        }
        else
        {
            posFailures.emplace_back(where + word + " expected POS '" + expectedPos + "' but got '" + result.pos +
                                     "' (" + result.note + ")");
        }

        if (dictMatch)
        {
            ++dictMatches;
        }
        else
        {
            dictFailures.emplace_back(where + word + " expected dictionary form '" + expectedDictForm + "' but got '" +
                                      result.dictionary_form + "' (" + result.note + ")");
        }

        if (posMatch && dictMatch)
        {
            ++fullMatches;
        }
    }

    ASSERT_GT(total, 0u) << "Regression dataset contained no rows";

    const double posAccuracy = static_cast<double>(posMatches) / static_cast<double>(total);
    const double dictAccuracy = static_cast<double>(dictMatches) / static_cast<double>(total);
    const double combinedAccuracy = static_cast<double>(fullMatches) / static_cast<double>(total);

    if (posAccuracy < 0.9)
    {
        std::ostringstream details;
        for (const auto &failure : posFailures)
        {
            details << failure << "\n";
        }
        ADD_FAILURE() << "POS accuracy " << posAccuracy << " below threshold. Failures:\n" << details.str();
    }

    if (dictAccuracy < 0.9)
    {
        std::ostringstream details;
        for (const auto &failure : dictFailures)
        {
            details << failure << "\n";
        }
        ADD_FAILURE() << "Dictionary accuracy " << dictAccuracy << " below threshold. Failures:\n" << details.str();
    }

    EXPECT_GE(posAccuracy, 0.9);
    EXPECT_GE(dictAccuracy, 0.9);
    EXPECT_GE(combinedAccuracy, 0.9);
}

// ============================================================================
// T068: Performance Profiling Test
// ============================================================================

/**
 * @test Profile analysis time for all test words
 *
 * Reads word_info_test_words.csv, analyzes every word, measures per-word
 * timing, and asserts every word completes in <500ms (target <200ms).
 * Prints a summary with min/max/mean/p95 timings.
 */
TEST_F(WordAnalyzerTest, PerformanceProfile)
{
    namespace fs = std::filesystem;
    namespace chrono = std::chrono;

    const std::vector<std::string> searchPaths = {"tests/data/word_info_test_words.csv",
                                                  "../tests/data/word_info_test_words.csv",
                                                  "../../tests/data/word_info_test_words.csv"};

    std::string csvPath;
    for (const auto &path : searchPaths)
    {
        if (fs::exists(path))
        {
            csvPath = path;
            break;
        }
    }
    if (csvPath.empty())
    {
        GTEST_SKIP() << "word_info_test_words.csv not found";
    }

    std::ifstream file(csvPath);
    ASSERT_TRUE(file.is_open()) << "Failed to open " << csvPath;

    std::vector<std::string> words;
    std::string line;
    while (std::getline(file, line))
    {
        if (line.empty() || line[0] == '#')
        {
            continue;
        }

        std::istringstream ss(line);
        std::string word;
        if (std::getline(ss, word, ','))
        {
            trimInPlace(word);
            if (!word.empty())
            {
                words.push_back(word);
            }
        }
    }

    ASSERT_GT(words.size(), 0u) << "No words loaded from CSV";

    // Debug builds are ~10-20x slower due to lack of optimizations and
    // extra assertions.  Use relaxed thresholds so the test is still
    // useful for catching regressions without false-failing in Debug.
#ifdef NDEBUG
    constexpr double kBasePerWordCeilingMs = 500.0;
    constexpr double kBaseMeanTargetMs = 200.0;
    constexpr double kBaseP95TargetMs = 500.0;
    const char *buildLabel = "Release";
#else
    constexpr double kBasePerWordCeilingMs = 10000.0;
    constexpr double kBaseMeanTargetMs = 5000.0;
    constexpr double kBaseP95TargetMs = 8000.0;
    const char *buildLabel = "Debug";
#endif

    // Shared CI runners are dramatically slower and far noisier than a
    // developer machine for this workload: the same commit measures ~2 ms
    // mean locally and ~160 ms mean (713 ms worst case) inside the Linux CI
    // container — roughly 80x, dominated by container I/O on the corpus
    // rather than by anything this code does.
    //
    // Absolute wall-clock limits therefore assert something about the runner,
    // not about KaiwaLens. Rather than delete the check on CI (which would
    // silently stop watching a property the product actually depends on), the
    // limits are scaled there. The multiplier is wide enough to absorb runner
    // noise and still catch a catastrophic regression — a 10x slowdown in the
    // analyzer would blow through even the scaled ceiling.
    //
    // The profile below is always printed, so the real numbers stay visible
    // on every run regardless of which limits applied.
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    const bool onSharedRunner = std::getenv("CI") != nullptr;
    const double slack = onSharedRunner ? 10.0 : 1.0;
    const double kPerWordCeilingMs = kBasePerWordCeilingMs * slack;
    const double kMeanTargetMs = kBaseMeanTargetMs * slack;
    const double kP95TargetMs = kBaseP95TargetMs * slack;
    const std::string profileLabel = std::string(buildLabel) + (onSharedRunner ? ", CI limits x10" : "");

    struct TimingEntry
    {
        std::string word;
        double ms;
    };

    std::vector<TimingEntry> timings;
    timings.reserve(words.size());

    // Warm up: first analyze() call loads Lua modules and opens DB connections,
    // which can take >500ms due to one-time initialization.  Run one untimed
    // call so the measurements reflect steady-state throughput.
    (void)analyzer->analyze(words.front());

    double totalMs = 0.0;
    double maxMs = 0.0;
    double minMs = std::numeric_limits<double>::max();
    std::string slowestWord;
    size_t exceeds200ms = 0;
    size_t stallsRemeasured = 0;

    for (const auto &word : words)
    {
        auto start = chrono::high_resolution_clock::now();
        auto result = analyzer->analyze(word);
        auto end = chrono::high_resolution_clock::now();

        double elapsed = chrono::duration<double, std::milli>(end - start).count();

        if (elapsed >= kPerWordCeilingMs)
        {
            // ONE over-ceiling call is the machine, not the analyzer (#343):
            // a sync client or CI neighbour blocking a read for seconds is
            // ordinary, and it produces exactly this shape — a multi-second
            // max over a single-digit P95. A genuine slow path reproduces on
            // the spot; a stall does not. Re-measure once and let the second
            // number be both the verdict and the recorded datum, with the
            // stall counted so the printed profile stays honest.
            auto retryStart = chrono::high_resolution_clock::now();
            (void)analyzer->analyze(word);
            auto retryEnd = chrono::high_resolution_clock::now();
            const double retryMs = chrono::duration<double, std::milli>(retryEnd - retryStart).count();
            EXPECT_LT(retryMs, kPerWordCeilingMs)
                << "Word '" << word << "' took " << elapsed << "ms and " << retryMs
                << "ms again on retry — reproducibly slow, not an I/O stall (limit " << kPerWordCeilingMs << "ms)";
            ++stallsRemeasured;
            elapsed = retryMs;
        }

        timings.push_back({word, elapsed});
        totalMs += elapsed;

        if (elapsed > maxMs)
        {
            maxMs = elapsed;
            slowestWord = word;
        }
        if (elapsed < minMs)
        {
            minMs = elapsed;
        }
        if (elapsed > 200.0)
        {
            ++exceeds200ms;
        }
    }

    // Sort timings for percentile calculation
    std::vector<double> sorted;
    sorted.reserve(timings.size());
    for (const auto &t : timings)
    {
        sorted.push_back(t.ms);
    }
    std::sort(sorted.begin(), sorted.end());

    const double meanMs = totalMs / static_cast<double>(words.size());
    const size_t p95Index = static_cast<size_t>(0.95 * static_cast<double>(sorted.size() - 1));
    const double p95Ms = sorted[p95Index];

    // Print profiling summary
    std::cout << "\n===== WordAnalyzer Performance Profile (" << profileLabel << ") =====\n"
              << "  Words analyzed: " << words.size() << "\n"
              << "  Total time:     " << totalMs << " ms\n"
              << "  Mean:           " << meanMs << " ms\n"
              << "  Min:            " << minMs << " ms\n"
              << "  Max:            " << maxMs << " ms (" << slowestWord << ")\n"
              << "  P95:            " << p95Ms << " ms\n"
              << "  Exceeds 200ms:  " << exceeds200ms << " / " << words.size() << "\n"
              << "  Stalls retried: " << stallsRemeasured << "\n"
              << "  Thresholds:     mean<" << kMeanTargetMs << "ms  P95<" << kP95TargetMs << "ms  per-word<"
              << kPerWordCeilingMs << "ms\n"
              << "=============================================\n"
              << std::endl;

    EXPECT_LT(meanMs, kMeanTargetMs) << "Mean analysis time exceeds " << kMeanTargetMs << "ms target (" << profileLabel
                                     << ")";
    EXPECT_LT(p95Ms, kP95TargetMs) << "P95 analysis time exceeds " << kP95TargetMs << "ms (" << profileLabel << ")";
}

/**
 * @test Issue #267: conjugation detection covers the full inflector form
 * inventory via the stemmer's match records, not just the six re-generated
 * forms. Before the fix, every one of these reported "This conjugation form
 * could not be identified".
 */
/**
 * @test The i-adjective table comes from inflection/adjective_i.lua through
 * the facade, the いい -> よ stem included (spec 030, Phase 8):
 * いい conjugates to よかった and よくない.
 */
TEST_F(WordAnalyzerTest, IiAdjectiveFormsComeFromLua)
{
    // The analyzer reads \u3044\u3044 as JMdict's adverb entry and builds no
    // table for it, so the path generateConjugationTable takes for an
    // i-adjective is exercised as the analyzer calls it: the adjective facade
    // over the Lua inflector, which knows the \u3088 stem.
    Grammar::AdjectiveInflector inflector;
    inflector.plainForm("\xe3\x81\x84\xe3\x81\x84");                                                         // ii
    EXPECT_EQ(inflector.restart().pastPlain().String(), "\xe3\x82\x88\xe3\x81\x8b\xe3\x81\xa3\xe3\x81\x9f"); // yokatta
    EXPECT_EQ(inflector.restart().presentNegative().String(),
              "\xe3\x82\x88\xe3\x81\x8f\xe3\x81\xaa\xe3\x81\x84");                                 // yokunai
    EXPECT_EQ(inflector.restart().adverbial().String(), "\xe3\x82\x88\xe3\x81\x8f");               // yoku
    EXPECT_EQ(inflector.restart().conjunctive().String(), "\xe3\x82\x88\xe3\x81\x8f\xe3\x81\xa6"); // yokute

    // And the analyzer's own table for a regular i-adjective carries the
    // adverbial form the facade now generates.
    const WordAnalysisResult result = analyzer->analyze("\xe9\xab\x98\xe3\x81\x84"); // takai
    bool adverbial = false;
    for (const auto &form : result.conjugation_table)
    {
        adverbial = adverbial || (form.form_label == "adverbial" && form.conjugation == "\xe9\xab\x98\xe3\x81\x8f");
    }
    EXPECT_TRUE(adverbial) << "no adverbial form in the table (pos='" << result.pos << "')";
}

TEST_F(WordAnalyzerTest, DetectsExtendedConjugationForms)
{
    struct Expectation
    {
        const char *dict;
        const char *labelFragment;
    };
    struct Case
    {
        const char *word;
        std::vector<Expectation> accepted; ///< analysis must match one of these
    };

    const std::vector<Case> cases = {
        {"書いている", {{"書く", "progressive"}}},
        // Genuinely two readings, and the Lua deinflection suite asserts both:
        // the ～ている chain down to 向く, and the lexicalized 向いている, which
        // is its own JMdict entry. Since #322 the analyzer no longer demotes
        // the stemmer's pick, so the least-stripped reading wins — consistent
        // with #290's principle that the written word outranks guesses about it.
        {"向いています", {{"向く", "polite progressive"}, {"向いている", "polite present"}}},
        // Rule-chain fallback (#286): forms outside the class catalogs get a
        // Yomitan-style chain label rendered from the deinflection trace.
        {"書かれた", {{"書く", "passive"}}},
        {"食べさせられていました", {{"食べる", "causative"}}},
        {"食べてる", {{"食べる", "contracted"}}},
        {"読んでいました", {{"読む", "polite past progressive"}}},
        {"食べたい", {{"食べる", "desiderative"}}},
        {"行けば", {{"行く", "conditional"}}},
        // Genuinely ambiguous: causative of 読む or potential of godan 読ます.
        {"読ませる", {{"読む", "causative"}, {"読ます", "potential"}}},
        {"書いてしまう", {{"書く", "completive"}}},
        {"見ながら", {{"見る", "simultaneous"}}},
        {"食べさせられる", {{"食べる", "causative-passive"}}},
        {"書きなさい", {{"書く", "polite imperative"}}},
        // すぎる compounds exist as dictionary entries in their own right.
        {"泳ぎすぎる", {{"泳ぐ", "excessive"}, {"泳ぎすぎる", "dictionary form"}}},
        {"待ってみる", {{"待つ", "attempt"}}},
        {"読んでおく", {{"読む", "preparatory"}}},
        {"食べよう", {{"食べる", "volitional"}}},
    };

    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.word);
        const auto result = analyzer->analyze(testCase.word);
        ASSERT_TRUE(result.conjugation.has_value())
            << "No conjugation detected for " << testCase.word << " (dict='" << result.dictionary_form << "')";

        const auto matches = [&](const Expectation &expectation)
        {
            return result.dictionary_form == expectation.dict &&
                   result.conjugation->form_type.find(expectation.labelFragment) != std::string::npos;
        };
        EXPECT_TRUE(std::any_of(testCase.accepted.begin(), testCase.accepted.end(), matches))
            << "Got dict='" << result.dictionary_form << "' form_type='" << result.conjugation->form_type << "'";
    }
}

/**
 * @test Issue #262: adjective conjugation detection works now that the
 * AdjectiveInflector Lua backend is registered. Na-adjectives previously
 * had no working path at all (the dispatcher reaches the keiyodoshi
 * module); i-adjective te-form comes from the fallback list, which is now
 * consulted regardless of backend availability.
 */
TEST_F(WordAnalyzerTest, DetectsAdjectiveConjugations)
{
    struct Case
    {
        const char *word;
        const char *expectedDict;
        const char *labelFragment;
    };

    const std::vector<Case> cases = {
        {"静かだった", "静か", "plain past"},      {"静かではない", "静か", "plain negative"},
        {"便利です", "便利", "polite present"},    {"楽しくて", "楽しい", "te-form"},
        {"高くなかった", "高い", "past negative"},
    };

    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.word);
        const auto result = analyzer->analyze(testCase.word);
        EXPECT_EQ(result.dictionary_form, testCase.expectedDict);
        ASSERT_TRUE(result.conjugation.has_value()) << "No conjugation detected for " << testCase.word << " (dict='"
                                                    << result.dictionary_form << "', pos='" << result.pos << "')";
        EXPECT_NE(result.conjugation->form_type.find(testCase.labelFragment), std::string::npos)
            << "form_type '" << result.conjugation->form_type << "' does not mention '" << testCase.labelFragment
            << "'";
    }
}

/**
 * @test Issue #271: whole-chain inputs get their grammar pattern named in
 * the note, even though the chain itself validates in no dictionary.
 */
TEST_F(WordAnalyzerTest, AnnotatesGrammarConstructions)
{
    const auto result = analyzer->analyze("行かなければならない");
    EXPECT_NE(result.note.find("なければならない"), std::string::npos) << "note: " << result.note;
    EXPECT_NE(result.note.find("must"), std::string::npos) << "note: " << result.note;

    // Plain single words must not accumulate pattern noise.
    const auto plain = analyzer->analyze("食べる");
    EXPECT_EQ(plain.note.find("Grammar pattern"), std::string::npos) << "note: " << plain.note;
}

/**
 * @test Ambiguous られる surfaces report both readings instead of silently
 * picking one.
 */
TEST_F(WordAnalyzerTest, AmbiguousRareruReportsBothReadings)
{
    const auto result = analyzer->analyze("食べられる");
    ASSERT_TRUE(result.conjugation.has_value());
    const auto &label = result.conjugation->form_type;
    EXPECT_NE(label.find("passive"), std::string::npos) << label;
    EXPECT_NE(label.find("potential"), std::string::npos) << label;
}

/**
 * @test GRAMMAR-CPP-SWEEP 2026-09-29, finding 3: a rule chain's tense,
 * polarity and formality come from the rule table's data, not from the
 * English of the rule names. Both surfaces reach the analyzer through the
 * chain path: no inflector method generates them whole.
 */
TEST_F(WordAnalyzerTest, ChainGrammarComesFromTheRuleTable)
{
    const auto passivePastNegative = analyzer->analyze(
        "\xe6\x9b\xb8\xe3\x81\x8b\xe3\x82\x8c\xe3\x81\xaa\xe3\x81\x8b\xe3\x81\xa3\xe3\x81\x9f"); // 書かれなかった
    ASSERT_TRUE(passivePastNegative.conjugation.has_value()) << passivePastNegative.note;
    EXPECT_EQ(passivePastNegative.conjugation->tense, "past");
    EXPECT_EQ(passivePastNegative.conjugation->polarity, "negative");
    EXPECT_EQ(passivePastNegative.conjugation->formality, "plain");

    const auto causativePassivePolitePast =
        analyzer->analyze("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\x95\xe3\x81\x9b\xe3\x82\x89\xe3\x82\x8c\xe3\x81\xa6\xe3\x81"
                          "\x84\xe3\x81\xbe\xe3\x81\x97\xe3\x81\x9f"); // 食べさせられていました
    ASSERT_TRUE(causativePassivePolitePast.conjugation.has_value()) << causativePassivePolitePast.note;
    EXPECT_EQ(causativePassivePolitePast.conjugation->tense, "past");
    EXPECT_EQ(causativePassivePolitePast.conjugation->polarity, "positive");
    EXPECT_EQ(causativePassivePolitePast.conjugation->formality, "polite");
}

/**
 * @test GRAMMAR-CPP-SWEEP 2026-09-29, finding 1: する normalisation kept only
 * for する itself. It used to fire for every word ending in する, so 愛する,
 * 関する and 勉強する all came back as する; and a conjugated サ変 compound
 * (勉強した) had no validated plain form at all, because JMdict lists 勉強,
 * not 勉強する.
 */
TEST_F(WordAnalyzerTest, SuruVerbsKeepTheirOwnLemma)
{
    const std::vector<std::pair<const char *, const char *>> cases = {
        {"愛する", "愛する"},           // a JMdict headword of its own (vs-s)
        {"関する", "関する"},           // likewise
        {"勉強する", "勉強する"},       // noun + する
        {"勉強した", "勉強する"},       // conjugated サ変 compound
        {"運動しています", "運動する"}, // through ～ている and ～ます
        {"する", "する"},               // the verb itself
        {"した", "する"},
        {"させる", "する"}, // its causative
    };
    for (const auto &[word, lemma] : cases)
    {
        SCOPED_TRACE(word);
        const auto result = analyzer->analyze(word);
        EXPECT_EQ(result.dictionary_form, lemma) << "note: " << result.note;
        EXPECT_EQ(result.pos, "Irregular verb");
    }
}

/*
 * A compound JMdict lacks is read by the analyser in its parts, and that
 * reading validates it (Stemmer.compoundPos, 2026-10-03): 闘い抜いた had no
 * dictionary form at all, and 154 of UD GSDLUW's 5172 forms were like it.
 * A guess the chains make of the same word is not a compound (赤 + 居る).
 */
TEST_F(WordAnalyzerTest, ACompoundTheDictionaryLacksIsRead)
{
    const std::vector<std::tuple<const char *, const char *, const char *>> cases = {
        {"\xE9\x97\x98\xE3\x81\x84\xE6\x8A\x9C\xE3\x81\x84\xE3\x81\x9F",
         "\xE9\x97\x98\xE3\x81\x84\xE6\x8A\x9C\xE3\x81\x8F", "Godan verb"}, // 闘い抜いた -> 闘い抜く
        {"\xE8\xA8\xB4\xE3\x81\x88\xE7\xB6\x9A\xE3\x81\x91\xE3\x81\xA6",
         "\xE8\xA8\xB4\xE3\x81\x88\xE7\xB6\x9A\xE3\x81\x91\xE3\x82\x8B", "Ichidan verb"}, // 訴え続けて -> 訴え続ける
        {"\xE8\xBF\xBD\xE5\x8A\xA0\xE7\xB7\xA8\xE5\x88\xB6\xE3\x81\x95\xE3\x82\x8C\xE3\x81\x9F",
         "\xE8\xBF\xBD\xE5\x8A\xA0\xE7\xB7\xA8\xE5\x88\xB6\xE3\x81\x99\xE3\x82\x8B",
         "Irregular verb"},                                                      // 追加編制された
        {"\xE8\xB5\xA4\xE3\x81\x84", "\xE8\xB5\xA4\xE3\x81\x84", "I-adjective"}, // 赤い stays 赤い, not 赤 + 居る
    };
    for (const auto &[word, lemma, pos] : cases)
    {
        SCOPED_TRACE(word);
        const auto result = analyzer->analyze(word);
        EXPECT_EQ(result.dictionary_form, lemma) << "note: " << result.note;
        EXPECT_EQ(result.pos, pos);
    }
}

/*
 * Spec 032 T026: an inflected surface UniDic knows is not the word as
 * written. UniDic files 帰ろう under its lexeme 返る and あつく under 厚い;
 * those matches had taken the as-written tier and beaten the stemmer's 帰る
 * and あつい (grammar corpus: volitional, adj_adverbial). The word as written
 * keeps that tier when it is a word of its own (開ける, は).
 */
TEST_F(WordAnalyzerTest, AnInflectedSurfaceUniDicKnowsIsNotTheWordAsWritten)
{
    const std::vector<std::pair<const char *, const char *>> cases = {
        {"\xE5\xB8\xB0\xE3\x82\x8D\xE3\x81\x86", "\xE5\xB8\xB0\xE3\x82\x8B"},             // 帰ろう -> 帰る
        {"\xE3\x81\x82\xE3\x81\xA4\xE3\x81\x8F", "\xE3\x81\x82\xE3\x81\xA4\xE3\x81\x84"}, // あつく -> あつい
        {"\xE9\x96\x8B\xE3\x81\x91\xE3\x82\x8B", "\xE9\x96\x8B\xE3\x81\x91\xE3\x82\x8B"}, // 開ける stays 開ける
    };
    for (const auto &[word, lemma] : cases)
    {
        SCOPED_TRACE(word);
        EXPECT_EQ(analyzer->analyze(word).dictionary_form, lemma);
    }
}

/*
 * Spec 032 T026: the book's word (Stemmer.bookLemma) is always weighed, and
 * counts whatever class hint the stemmer gave its plain form. すれば had
 * する among its candidates with an ichidan hint, so the expression すれば
 * won; ありえない never had ある at all (grammar corpus: conditional_ba,
 * potential_uru).
 */
TEST_F(WordAnalyzerTest, TheBooksWordIsAlwaysWeighed)
{
    const std::vector<std::pair<const char *, const char *>> cases = {
        {"\xE3\x81\x99\xE3\x82\x8C\xE3\x81\xB0", "\xE3\x81\x99\xE3\x82\x8B"}, // すれば -> する
        {"\xE3\x81\x82\xE3\x82\x8A\xE3\x81\x88\xE3\x81\xAA\xE3\x81\x84",
         "\xE3\x81\x82\xE3\x82\x8B"}, // ありえない -> ある
    };
    for (const auto &[word, lemma] : cases)
    {
        SCOPED_TRACE(word);
        EXPECT_EQ(analyzer->analyze(word).dictionary_form, lemma);
    }
}

} // anonymous namespace
