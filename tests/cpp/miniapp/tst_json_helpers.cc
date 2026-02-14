/**
 * @file tst_json_helpers.cc
 * @brief GoogleTest suite for JSON serialization functions
 * @details Tests DictionaryEntryResponse, ExampleSentence serialization to Crow JSON
 */

#include <gtest/gtest.h>
#include "json_helpers.hpp"

using namespace KaiwaLens::MiniApp;

// ============================================================
// Sense Serialization Tests
// ============================================================

TEST(JsonHelpersTest, SerializeEmptySense) {
    Sense sense;
    
    auto j = toJson(sense);
    
    EXPECT_EQ(j["gloss"].s(), "");
    EXPECT_EQ(j["pos"].s(), "");
    EXPECT_EQ(j["tags"].size(), 0);
}

TEST(JsonHelpersTest, SerializeSenseBasic) {
    Sense sense;
    sense.gloss = "to eat";
    sense.pos = "Ichidan verb";
    
    auto j = toJson(sense);
    
    EXPECT_EQ(j["gloss"].s(), "to eat");
    EXPECT_EQ(j["pos"].s(), "Ichidan verb");
}

TEST(JsonHelpersTest, SerializeSenseWithTags) {
    Sense sense;
    sense.gloss = "to go";
    sense.pos = "verb";
    sense.tags.push_back("common");
    sense.tags.push_back("basic");
    
    auto j = toJson(sense);
    
    EXPECT_EQ(j["tags"].size(), 2);
    EXPECT_EQ(j["tags"][0].s(), "common");
    EXPECT_EQ(j["tags"][1].s(), "basic");
}

// ============================================================
// DictionaryEntryResponse Serialization Tests
// ============================================================

TEST(JsonHelpersTest, SerializeEmptyDictionaryEntry) {
    DictionaryEntryResponse entry;
    
    auto j = toJson(entry);
    
    EXPECT_EQ(j["headword"].s(), "");
    EXPECT_EQ(j["readings"].size(), 0);
    EXPECT_EQ(j["senses"].size(), 0);
    EXPECT_EQ(j["frequency"].i(), 0);
}

TEST(JsonHelpersTest, SerializeDictionaryEntryBasic) {
    DictionaryEntryResponse entry;
    entry.headword = "猫";
    entry.readings.push_back("ねこ");
    entry.jlpt_level = "N5";
    entry.frequency = 1234;
    
    auto j = toJson(entry);
    
    EXPECT_EQ(j["headword"].s(), "猫");
    EXPECT_EQ(j["readings"].size(), 1);
    EXPECT_EQ(j["readings"][0].s(), "ねこ");
    EXPECT_EQ(j["jlpt_level"].s(), "N5");
    EXPECT_EQ(j["frequency"].i(), 1234);
}

TEST(JsonHelpersTest, SerializeDictionaryEntryWithMultipleReadings) {
    DictionaryEntryResponse entry;
    entry.headword = "日本";
    entry.readings.push_back("にほん");
    entry.readings.push_back("にっぽん");
    
    auto j = toJson(entry);
    
    EXPECT_EQ(j["readings"].size(), 2);
    EXPECT_EQ(j["readings"][0].s(), "にほん");
    EXPECT_EQ(j["readings"][1].s(), "にっぽん");
}

TEST(JsonHelpersTest, SerializeDictionaryEntryWithSenses) {
    DictionaryEntryResponse entry;
    entry.headword = "食べる";
    entry.readings.push_back("たべる");
    
    Sense sense1;
    sense1.pos = "Ichidan verb";
    sense1.gloss = "to eat";
    
    Sense sense2;
    sense2.pos = "transitive verb";
    sense2.gloss = "to live off";
    
    entry.senses.push_back(sense1);
    entry.senses.push_back(sense2);
    
    auto j = toJson(entry);
    
    EXPECT_EQ(j["senses"].size(), 2);
    EXPECT_EQ(j["senses"][0]["pos"].s(), "Ichidan verb");
    EXPECT_EQ(j["senses"][0]["gloss"].s(), "to eat");
    EXPECT_EQ(j["senses"][1]["pos"].s(), "transitive verb");
    EXPECT_EQ(j["senses"][1]["gloss"].s(), "to live off");
}

TEST(JsonHelpersTest, SerializeDictionaryEntryUTF8) {
    DictionaryEntryResponse entry;
    entry.headword = "日本語";
    entry.readings.push_back("にほんご");
    
    Sense sense;
    sense.gloss = "Japanese (language)";
    sense.pos = "noun";
    entry.senses.push_back(sense);
    
    auto j = toJson(entry);
    
    EXPECT_EQ(j["headword"].s(), "日本語");
    EXPECT_EQ(j["readings"][0].s(), "にほんご");
    EXPECT_EQ(j["senses"][0]["gloss"].s(), "Japanese (language)");
}

// ============================================================
// ExampleSentence Serialization Tests
// ============================================================

TEST(JsonHelpersTest, SerializeEmptyExampleSentence) {
    ExampleSentence example;
    
    auto j = toJson(example);
    
    EXPECT_EQ(j["japanese"].s(), "");
    EXPECT_EQ(j["english"].s(), "");
    EXPECT_EQ(j["reading"].s(), "");
    EXPECT_EQ(j["matched_word"].s(), "");
    EXPECT_EQ(j["source"].s(), "");
}

TEST(JsonHelpersTest, SerializeExampleSentenceBasic) {
    ExampleSentence example;
    example.japanese = "猫が好きです。";
    example.english = "I like cats.";
    example.reading = "ねこがすきです。";
    example.matched_word = "猫";
    example.source = "Tatoeba";
    
    auto j = toJson(example);
    
    EXPECT_EQ(j["japanese"].s(), "猫が好きです。");
    EXPECT_EQ(j["english"].s(), "I like cats.");
    EXPECT_EQ(j["reading"].s(), "ねこがすきです。");
    EXPECT_EQ(j["matched_word"].s(), "猫");
    EXPECT_EQ(j["source"].s(), "Tatoeba");
}

TEST(JsonHelpersTest, SerializeExampleSentenceUTF8) {
    ExampleSentence example;
    example.japanese = "私は毎日日本語を勉強します。";
    example.english = "I study Japanese every day.";
    example.source = "Tatoeba";
    
    auto j = toJson(example);
    
    EXPECT_EQ(j["japanese"].s(), "私は毎日日本語を勉強します。");
    EXPECT_EQ(j["english"].s(), "I study Japanese every day.");
}

// ============================================================
// ErrorResponse Serialization Tests
// ============================================================

TEST(JsonHelpersTest, SerializeErrorResponse) {
    ErrorResponse error;
    error.error = "Test error message";
    error.details = "Additional details";
    error.code = "TEST_ERROR";
    
    auto j = toJson(error);
    
    EXPECT_EQ(j["error"].s(), "Test error message");
    EXPECT_EQ(j["details"].s(), "Additional details");
    EXPECT_EQ(j["code"].s(), "TEST_ERROR");
}

TEST(JsonHelpersTest, SerializeErrorResponseEmpty) {
    ErrorResponse error;
    
    auto j = toJson(error);
    
    EXPECT_EQ(j["error"].s(), "");
    EXPECT_EQ(j["details"].s(), "");
    EXPECT_EQ(j["code"].s(), "");
}

TEST(JsonHelpersTest, SerializeErrorResponseUTF8) {
    ErrorResponse error;
    error.error = "エラーが発生しました";
    error.details = "詳細情報";
    error.code = "UTF8_ERROR";
    
    auto j = toJson(error);
    
    EXPECT_EQ(j["error"].s(), "エラーが発生しました");
    EXPECT_EQ(j["details"].s(), "詳細情報");
}

// ============================================================
// ResponseMetadata Serialization Tests
// ============================================================

TEST(JsonHelpersTest, SerializeResponseMetadata) {
    ResponseMetadata metadata;
    metadata.query = "猫";
    metadata.mode = "dict";
    metadata.result_count = 5;
    metadata.latency_ms = 42;
    metadata.from_cache = true;
    
    auto j = toJson(metadata);
    
    EXPECT_EQ(j["query"].s(), "猫");
    EXPECT_EQ(j["mode"].s(), "dict");
    EXPECT_EQ(j["result_count"].u(), 5);
    EXPECT_EQ(j["latency_ms"].u(), 42);
    EXPECT_EQ(j["from_cache"].b(), true);
}

TEST(JsonHelpersTest, SerializeResponseMetadataFalseCache) {
    ResponseMetadata metadata;
    metadata.query = "test";
    metadata.mode = "example";
    metadata.result_count = 0;
    metadata.latency_ms = 100;
    metadata.from_cache = false;
    
    auto j = toJson(metadata);
    
    EXPECT_EQ(j["from_cache"].b(), false);
    EXPECT_EQ(j["result_count"].u(), 0);
}

// ============================================================
// Conversion Tests (DictionaryEntry to DictionaryEntryResponse)
// ============================================================

TEST(JsonHelpersTest, ConvertDictionaryEntryBasic) {
    DictionaryEntry entry;
    entry.headword = "猫";
    entry.readings.push_back("ねこ");
    entry.glosses.push_back("cat");
    entry.pos_tags.push_back("noun");
    entry.frequency = 1000;
    entry.jlpt_level = "N5";
    
    auto response = toDictionaryEntryResponse(entry);
    
    EXPECT_EQ(response.headword, "猫");
    EXPECT_EQ(response.readings.size(), 1);
    EXPECT_EQ(response.readings[0], "ねこ");
    EXPECT_EQ(response.senses.size(), 1);
    EXPECT_EQ(response.senses[0].gloss, "cat");
    EXPECT_EQ(response.senses[0].pos, "noun");
    EXPECT_EQ(response.frequency, 1000);
    EXPECT_EQ(response.jlpt_level, "N5");
}

TEST(JsonHelpersTest, ConvertDictionaryEntryMultipleGlosses) {
    DictionaryEntry entry;
    entry.headword = "食べる";
    entry.glosses.push_back("to eat");
    entry.glosses.push_back("to live off");
    entry.pos_tags.push_back("verb");
    entry.pos_tags.push_back("verb");
    
    auto response = toDictionaryEntryResponse(entry);
    
    EXPECT_EQ(response.senses.size(), 2);
    EXPECT_EQ(response.senses[0].gloss, "to eat");
    EXPECT_EQ(response.senses[1].gloss, "to live off");
}

TEST(JsonHelpersTest, ConvertDictionaryEntryMissingPOS) {
    DictionaryEntry entry;
    entry.headword = "test";
    entry.glosses.push_back("meaning 1");
    entry.glosses.push_back("meaning 2");
    // Only one POS tag for two glosses
    entry.pos_tags.push_back("noun");
    
    auto response = toDictionaryEntryResponse(entry);
    
    EXPECT_EQ(response.senses.size(), 2);
    EXPECT_EQ(response.senses[0].pos, "noun");
    EXPECT_EQ(response.senses[1].pos, "unknown");  // Missing POS defaults to "unknown"
}
