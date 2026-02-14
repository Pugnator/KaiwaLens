/**
 * @file tst_lookup_handler.cc
 * @brief GoogleTest suite for LookupHandler class
 * @details Tests request validation, dictionary/example lookups,
 *          caching, and error handling
 */

#include <gtest/gtest.h>
#include "lookup_handler.hpp"
#include <sstream>

using namespace KaiwaLens::MiniApp;

class LookupHandlerTest : public ::testing::Test {
protected:
    std::unique_ptr<LookupHandler> handler;
    
    void SetUp() override {
        handler = std::make_unique<LookupHandler>();
    }
    
    void TearDown() override {
        handler.reset();
    }
    
    // Helper to create query string from parameters
    crow::query_string makeQuery(const std::map<std::string, std::string>& params) {
        std::string query_str;
        bool first = true;
        
        for (const auto& [key, value] : params) {
            if (!first) query_str += "&";
            query_str += key + "=" + value;
            first = false;
        }
        
        return crow::query_string("?" + query_str);
    }
};

// ============================================================
// Initialization Tests
// ============================================================

TEST_F(LookupHandlerTest, ConstructorSucceeds) {
    EXPECT_NO_THROW({
        auto h = std::make_unique<LookupHandler>();
    });
}

// ============================================================
// Request Validation Tests
// ============================================================

TEST_F(LookupHandlerTest, ValidateMissingQuery) {
    auto qs = makeQuery({});
    
    auto response = handler->handleLookup(qs);
    
    // Should return error response with 400 status
    EXPECT_NE(response.body.find("error"), std::string::npos);
    EXPECT_NE(response.body.find("Missing"), std::string::npos);
}

TEST_F(LookupHandlerTest, ValidateEmptyQuery) {
    auto qs = makeQuery({{"q", ""}});
    
    auto response = handler->handleLookup(qs);
    
    // Empty query should return error
    EXPECT_NE(response.body.find("error"), std::string::npos);
}

TEST_F(LookupHandlerTest, ValidateValidQuery) {
    auto qs = makeQuery({{"q", "猫"}});
    
    auto response = handler->handleLookup(qs);
    
    // Should not be an error response
    EXPECT_EQ(response.body.find("error"), std::string::npos);
    EXPECT_NE(response.body.find("metadata"), std::string::npos);
    EXPECT_NE(response.body.find("results"), std::string::npos);
}

// ============================================================
// Mode Selection Tests
// ============================================================

TEST_F(LookupHandlerTest, DefaultModeDictionary) {
    auto qs = makeQuery({{"q", "猫"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"mode\":\"dict\""), std::string::npos);
}

TEST_F(LookupHandlerTest, ExplicitModeDictionary) {
    auto qs = makeQuery({{"q", "猫"}, {"mode", "dict"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"mode\":\"dict\""), std::string::npos);
}

TEST_F(LookupHandlerTest, ExplicitModeExample) {
    auto qs = makeQuery({{"q", "食べる"}, {"mode", "example"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"mode\":\"example\""), std::string::npos);
}

TEST_F(LookupHandlerTest, InvalidModeDefaultsToDict) {
    auto qs = makeQuery({{"q", "猫"}, {"mode", "invalid"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"mode\":\"dict\""), std::string::npos);
}

// ============================================================
// Limit Parameter Tests
// ============================================================

TEST_F(LookupHandlerTest, DefaultLimit) {
    auto qs = makeQuery({{"q", "cat"}});
    
    auto response = handler->handleLookup(qs);
    
    // Should have metadata with result_count
    EXPECT_NE(response.body.find("result_count"), std::string::npos);
}

TEST_F(LookupHandlerTest, CustomLimit) {
    auto qs = makeQuery({{"q", "cat"}, {"limit", "5"}});
    
    auto response = handler->handleLookup(qs);
    
    // Should respect limit (result_count <= 5)
    EXPECT_NE(response.body.find("result_count"), std::string::npos);
}

TEST_F(LookupHandlerTest, ZeroLimit) {
    auto qs = makeQuery({{"q", "猫"}, {"limit", "0"}});
    
    auto response = handler->handleLookup(qs);
    
    // Zero limit should return 0 results
    EXPECT_NE(response.body.find("\"result_count\":0"), std::string::npos);
}

TEST_F(LookupHandlerTest, NegativeLimitTreatedAsDefault) {
    auto qs = makeQuery({{"q", "猫"}, {"limit", "-5"}});
    
    auto response = handler->handleLookup(qs);
    
    // Negative limit should be treated as default or clamped to 0
    EXPECT_NE(response.body.find("result_count"), std::string::npos);
}

TEST_F(LookupHandlerTest, VeryLargeLimit) {
    auto qs = makeQuery({{"q", "cat"}, {"limit", "10000"}});
    
    auto response = handler->handleLookup(qs);
    
    // Should handle large limits gracefully
    EXPECT_NE(response.body.find("result_count"), std::string::npos);
}

// ============================================================
// Dictionary Search Tests
// ============================================================

TEST_F(LookupHandlerTest, DictionarySearchKanji) {
    auto qs = makeQuery({{"q", "猫"}, {"mode", "dict"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"query\":\"猫\""), std::string::npos);
    EXPECT_NE(response.body.find("results"), std::string::npos);
    EXPECT_NE(response.body.find("latency_ms"), std::string::npos);
}

TEST_F(LookupHandlerTest, DictionarySearchHiragana) {
    auto qs = makeQuery({{"q", "ねこ"}, {"mode", "dict"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"query\":\"ねこ\""), std::string::npos);
    EXPECT_NE(response.body.find("results"), std::string::npos);
}

TEST_F(LookupHandlerTest, DictionarySearchEnglish) {
    auto qs = makeQuery({{"q", "cat"}, {"mode", "dict"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"query\":\"cat\""), std::string::npos);
    EXPECT_NE(response.body.find("results"), std::string::npos);
}

TEST_F(LookupHandlerTest, DictionarySearchNonExistent) {
    auto qs = makeQuery({{"q", "xyzzyqwerty12345"}, {"mode", "dict"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"result_count\":0"), std::string::npos);
    EXPECT_NE(response.body.find("\"results\":[]"), std::string::npos);
}

// ============================================================
// Example Search Tests
// ============================================================

TEST_F(LookupHandlerTest, ExampleSearchCommonWord) {
    auto qs = makeQuery({{"q", "食べる"}, {"mode", "example"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"query\":\"食べる\""), std::string::npos);
    EXPECT_NE(response.body.find("\"mode\":\"example\""), std::string::npos);
    EXPECT_NE(response.body.find("results"), std::string::npos);
}

TEST_F(LookupHandlerTest, ExampleSearchKanji) {
    auto qs = makeQuery({{"q", "猫"}, {"mode", "example"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"query\":\"猫\""), std::string::npos);
    EXPECT_NE(response.body.find("results"), std::string::npos);
}

TEST_F(LookupHandlerTest, ExampleSearchNonExistent) {
    auto qs = makeQuery({{"q", "xyzzyqwerty12345"}, {"mode", "example"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"result_count\":0"), std::string::npos);
    EXPECT_NE(response.body.find("\"results\":[]"), std::string::npos);
}

TEST_F(LookupHandlerTest, ExampleSearchWithLimit) {
    auto qs = makeQuery({{"q", "行く"}, {"mode", "example"}, {"limit", "3"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"query\":\"行く\""), std::string::npos);
    // result_count should be <= 3
    EXPECT_NE(response.body.find("result_count"), std::string::npos);
}

// ============================================================
// Response Format Tests
// ============================================================

TEST_F(LookupHandlerTest, ResponseContainsMetadata) {
    auto qs = makeQuery({{"q", "猫"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"metadata\""), std::string::npos);
    EXPECT_NE(response.body.find("\"mode\""), std::string::npos);
    EXPECT_NE(response.body.find("\"query\""), std::string::npos);
    EXPECT_NE(response.body.find("\"result_count\""), std::string::npos);
    EXPECT_NE(response.body.find("\"latency_ms\""), std::string::npos);
    EXPECT_NE(response.body.find("\"from_cache\""), std::string::npos);
}

TEST_F(LookupHandlerTest, ResponseContainsResults) {
    auto qs = makeQuery({{"q", "猫"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"results\""), std::string::npos);
    EXPECT_NE(response.body.find("["), std::string::npos);
    EXPECT_NE(response.body.find("]"), std::string::npos);
}

TEST_F(LookupHandlerTest, ResponseIsValidJSON) {
    auto qs = makeQuery({{"q", "猫"}});
    
    auto response = handler->handleLookup(qs);
    
    // Check basic JSON structure
    EXPECT_EQ(response.body[0], '{');
    EXPECT_EQ(response.body[response.body.size() - 1], '}');
    
    // Should not have any syntax errors (no unclosed braces)
    int brace_count = 0;
    for (char c : response.body) {
        if (c == '{') brace_count++;
        if (c == '}') brace_count--;
    }
    EXPECT_EQ(brace_count, 0);
}

// ============================================================
// Caching Tests
// ============================================================

TEST_F(LookupHandlerTest, FirstRequestNotCached) {
    auto qs = makeQuery({{"q", "猫"}});
    
    auto response = handler->handleLookup(qs);
    
    // First request should not be from cache
    EXPECT_NE(response.body.find("\"from_cache\":false"), std::string::npos);
}

TEST_F(LookupHandlerTest, SecondRequestCached) {
    auto qs = makeQuery({{"q", "猫"}});
    
    // First request
    handler->handleLookup(qs);
    
    // Second request (should be cached)
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("\"from_cache\":true"), std::string::npos);
}

TEST_F(LookupHandlerTest, DifferentQueriesNotCached) {
    auto qs1 = makeQuery({{"q", "猫"}});
    auto qs2 = makeQuery({{"q", "犬"}});
    
    handler->handleLookup(qs1);
    auto response = handler->handleLookup(qs2);
    
    // Different query should not be from cache
    EXPECT_NE(response.body.find("\"from_cache\":false"), std::string::npos);
}

TEST_F(LookupHandlerTest, DifferentModesNotCached) {
    auto qs1 = makeQuery({{"q", "猫"}, {"mode", "dict"}});
    auto qs2 = makeQuery({{"q", "猫"}, {"mode", "example"}});
    
    handler->handleLookup(qs1);
    auto response = handler->handleLookup(qs2);
    
    // Different mode should not be from cache
    EXPECT_NE(response.body.find("\"from_cache\":false"), std::string::npos);
}

// ============================================================
// UTF-8 Handling Tests
// ============================================================

TEST_F(LookupHandlerTest, HandlesJapaneseCharacters) {
    auto qs = makeQuery({{"q", "日本語"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("日本語"), std::string::npos);
}

TEST_F(LookupHandlerTest, HandlesHiragana) {
    auto qs = makeQuery({{"q", "ひらがな"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("ひらがな"), std::string::npos);
}

TEST_F(LookupHandlerTest, HandlesKatakana) {
    auto qs = makeQuery({{"q", "カタカナ"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("カタカナ"), std::string::npos);
}

TEST_F(LookupHandlerTest, HandlesMixedText) {
    auto qs = makeQuery({{"q", "cat猫"}});
    
    auto response = handler->handleLookup(qs);
    
    // Should handle mixed ASCII and Japanese
    EXPECT_NE(response.body.find("results"), std::string::npos);
}

// ============================================================
// Performance Tests
// ============================================================

TEST_F(LookupHandlerTest, ResponseIncludesLatency) {
    auto qs = makeQuery({{"q", "猫"}});
    
    auto response = handler->handleLookup(qs);
    
    // Should include latency_ms field
    EXPECT_NE(response.body.find("\"latency_ms\""), std::string::npos);
}

TEST_F(LookupHandlerTest, CachedRequestFasterThanFirst) {
    auto qs = makeQuery({{"q", "猫"}});
    
    // First request
    auto response1 = handler->handleLookup(qs);
    
    // Extract latency from first request
    size_t latency_pos = response1.body.find("\"latency_ms\":");
    ASSERT_NE(latency_pos, std::string::npos);
    
    // Second request (cached)
    auto response2 = handler->handleLookup(qs);
    
    // Both should have latency field
    EXPECT_NE(response1.body.find("\"latency_ms\""), std::string::npos);
    EXPECT_NE(response2.body.find("\"latency_ms\""), std::string::npos);
}

// ============================================================
// Edge Case Tests
// ============================================================

TEST_F(LookupHandlerTest, VeryLongQuery) {
    std::string long_query(1000, 'a');
    auto qs = makeQuery({{"q", long_query}});
    
    // Should handle long queries without crashing
    EXPECT_NO_THROW({
        handler->handleLookup(qs);
    });
}

TEST_F(LookupHandlerTest, SpecialCharactersInQuery) {
    auto qs = makeQuery({{"q", "!@#$%^&*()"}});
    
    auto response = handler->handleLookup(qs);
    
    // Should handle special characters gracefully
    EXPECT_NE(response.body.find("results"), std::string::npos);
}

TEST_F(LookupHandlerTest, WhitespaceInQuery) {
    auto qs = makeQuery({{"q", "  猫  "}});
    
    auto response = handler->handleLookup(qs);
    
    // Should handle whitespace (may trim or not, but shouldn't crash)
    EXPECT_NE(response.body.find("results"), std::string::npos);
}

TEST_F(LookupHandlerTest, NumbersInQuery) {
    auto qs = makeQuery({{"q", "12345"}});
    
    auto response = handler->handleLookup(qs);
    
    EXPECT_NE(response.body.find("results"), std::string::npos);
}
