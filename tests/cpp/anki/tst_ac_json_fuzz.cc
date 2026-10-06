/**
 * @file tst_ac_json_fuzz.cc
 * @brief Fuzz-style edge-case tests for the JSON parser.
 *
 * Feeds the parser with malformed, truncated, deeply nested, and oversized
 * inputs to ensure no crashes and reasonable error returns.
 */

#include <cstdint>
#include <gtest/gtest.h>
#include "nihongo/anki/ac_json.hh"
#include <string>

using namespace Anki;

// ═══════════════════════════ Empty / Null Inputs ════════════════════════

TEST(AcJsonFuzz, EmptyString)
{
    auto val = parseJson("");
    EXPECT_FALSE(val.has_value());
}

TEST(AcJsonFuzz, WhitespaceOnly)
{
    auto val = parseJson("   \t\n\r  ");
    EXPECT_FALSE(val.has_value());
}

TEST(AcJsonFuzz, BareNull)
{
    auto val = parseJson("null");
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isNull());
}

TEST(AcJsonFuzz, BareTrue)
{
    auto val = parseJson("true");
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isBool());
    EXPECT_TRUE(val->asBool());
}

TEST(AcJsonFuzz, BareFalse)
{
    auto val = parseJson("false");
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isBool());
    EXPECT_FALSE(val->asBool());
}

TEST(AcJsonFuzz, BareNumber)
{
    auto val = parseJson("42");
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isNumber());
    EXPECT_EQ(val->asInt(), 42);
}

TEST(AcJsonFuzz, BareNegativeNumber)
{
    auto val = parseJson("-99");
    ASSERT_TRUE(val.has_value());
    EXPECT_EQ(val->asInt(), -99);
}

TEST(AcJsonFuzz, BareString)
{
    auto val = parseJson("\"hello\"");
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isString());
    EXPECT_EQ(val->asString(), "hello");
}

// ═══════════════════════════ Truncated JSON ═════════════════════════════

TEST(AcJsonFuzz, TruncatedObject)
{
    auto val = parseJson("{\"key\": \"va");
    EXPECT_FALSE(val.has_value());
}

TEST(AcJsonFuzz, TruncatedArray)
{
    auto val = parseJson("[1, 2, 3");
    EXPECT_FALSE(val.has_value());
}

TEST(AcJsonFuzz, TruncatedString)
{
    auto val = parseJson("\"incomplete");
    EXPECT_FALSE(val.has_value());
}

TEST(AcJsonFuzz, TruncatedKeyword)
{
    auto val = parseJson("tru");
    EXPECT_FALSE(val.has_value());
}

TEST(AcJsonFuzz, TruncatedNested)
{
    auto val = parseJson("{\"a\":{\"b\":");
    EXPECT_FALSE(val.has_value());
}

TEST(AcJsonFuzz, MissingValue)
{
    auto val = parseJson("{\"key\":}");
    EXPECT_FALSE(val.has_value());
}

// ═══════════════════════════ Deeply Nested ═══════════════════════════════

TEST(AcJsonFuzz, DeeplyNestedArray50)
{
    // 50 levels of nested arrays
    std::string json;
    for (int32_t i = 0; i < 50; ++i)
    {
        json += "[";
    }
    json += "1";
    for (int32_t i = 0; i < 50; ++i)
    {
        json += "]";
    }

    auto val = parseJson(json);
    // Should parse without crashing (stack depth depends on implementation)
    // Either succeeds or gracefully fails
    if (val.has_value())
    {
        EXPECT_TRUE(val->isArray());
    }
}

TEST(AcJsonFuzz, DeeplyNestedObject20)
{
    // 20 levels of nested objects
    std::string json;
    for (int32_t i = 0; i < 20; ++i)
    {
        json += "{\"L" + std::to_string(i) + "\":";
    }
    json += "42";
    for (int32_t i = 0; i < 20; ++i)
    {
        json += "}";
    }

    auto val = parseJson(json);
    if (val.has_value())
    {
        EXPECT_TRUE(val->isObject());
    }
}

// ═══════════════════════════ Large Strings ═══════════════════════════════

TEST(AcJsonFuzz, LargeString10KB)
{
    std::string bigContent(10000, 'A');
    std::string json = "\"" + bigContent + "\"";
    auto val = parseJson(json);
    ASSERT_TRUE(val.has_value());
    EXPECT_EQ(val->asString().size(), 10000u);
}

TEST(AcJsonFuzz, LargeArray1000Elements)
{
    std::string json = "[";
    for (int32_t i = 0; i < 1000; ++i)
    {
        if (i > 0)
        {
            json += ",";
        }
        json += std::to_string(i);
    }
    json += "]";
    auto val = parseJson(json);
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isArray());
    EXPECT_EQ(val->size(), 1000u);
}

// ═══════════════════════════ Non-UTF-8 / Binary ═════════════════════════

TEST(AcJsonFuzz, NonUtf8Bytes)
{
    // NUL bytes inside JSON should not crash
    std::string json = "{\"key\": \"val\"}";
    json[6] = '\x80'; // Invalid UTF-8 leading byte
    auto val = parseJson(json);
    // Should either parse or fail gracefully, not crash
    (void)val;
}

TEST(AcJsonFuzz, ControlCharactersInString)
{
    // Raw control characters in JSON string (invalid per spec)
    std::string json = "\"hello\x01world\"";
    auto val = parseJson(json);
    // Implementation may accept or reject; must not crash
    (void)val;
}

// ═══════════════════════════ AnkiConnect Envelope ════════════════════════

TEST(AcJsonFuzz, MissingResultKey)
{
    auto val = parseJson("{\"error\": null}");
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isObject());
    // result should not exist
    EXPECT_FALSE(val->has("result"));
}

TEST(AcJsonFuzz, MissingErrorKey)
{
    auto val = parseJson("{\"result\": 6}");
    ASSERT_TRUE(val.has_value());
    EXPECT_FALSE(val->has("error"));
}

TEST(AcJsonFuzz, WrongResultTypeString)
{
    // result is a string instead of expected int/array
    auto val = parseJson("{\"result\": \"unexpected\", \"error\": null}");
    ASSERT_TRUE(val.has_value());
    ASSERT_TRUE(val->has("result"));
    const auto &r = (*val)["result"];
    EXPECT_TRUE(r.isString());
    EXPECT_EQ(r.asString(), "unexpected");
}

TEST(AcJsonFuzz, NullResultWithError)
{
    auto val = parseJson("{\"result\": null, \"error\": \"something went wrong\"}");
    ASSERT_TRUE(val.has_value());
    ASSERT_TRUE(val->has("error"));
    const auto &e = (*val)["error"];
    EXPECT_EQ(e.asString(), "something went wrong");
}

TEST(AcJsonFuzz, ErrorAsObject)
{
    auto val = parseJson("{\"result\": null, \"error\": {\"code\": 1, \"msg\": \"bad\"}}");
    ASSERT_TRUE(val.has_value());
    ASSERT_TRUE(val->has("error"));
    const auto &e = (*val)["error"];
    EXPECT_TRUE(e.isObject());
}

// ═══════════════════════════ Edge Cases ══════════════════════════════════

TEST(AcJsonFuzz, TrailingCommaInObject)
{
    auto val = parseJson("{\"a\": 1, \"b\": 2,}");
    // Some parsers tolerate trailing commas, others reject.
    // Must not crash.
    (void)val;
}

TEST(AcJsonFuzz, TrailingCommaInArray)
{
    auto val = parseJson("[1, 2, 3,]");
    (void)val;
}

TEST(AcJsonFuzz, DuplicateKeys)
{
    auto val = parseJson("{\"a\": 1, \"a\": 2}");
    // Last value wins or first wins — must not crash
    if (val.has_value())
    {
        ASSERT_TRUE(val->has("a"));
    }
}

TEST(AcJsonFuzz, UnicodeEscape4Digits)
{
    auto val = parseJson("\"\\u0041\""); // 'A'
    ASSERT_TRUE(val.has_value());
    EXPECT_EQ(val->asString(), "A");
}

TEST(AcJsonFuzz, UnicodeEscapeSurrogatePairValid)
{
    // U+1F600 (😀) = \uD83D\uDE00
    auto val = parseJson("\"\\uD83D\\uDE00\"");
    if (val.has_value())
    {
        EXPECT_FALSE(val->asString().empty());
    }
}

TEST(AcJsonFuzz, UnicodeEscapeIncompleteSurrogate)
{
    // High surrogate without low surrogate
    auto val = parseJson("\"\\uD83D\"");
    // Must not crash
    (void)val;
}

TEST(AcJsonFuzz, EmptyObject)
{
    auto val = parseJson("{}");
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isObject());
}

TEST(AcJsonFuzz, EmptyArray)
{
    auto val = parseJson("[]");
    ASSERT_TRUE(val.has_value());
    EXPECT_TRUE(val->isArray());
}

TEST(AcJsonFuzz, NestedEmptyContainers)
{
    auto val = parseJson("{\"a\": [], \"b\": {}, \"c\": [{}]}");
    ASSERT_TRUE(val.has_value());
    ASSERT_TRUE(val->has("a"));
    const auto &a = (*val)["a"];
    EXPECT_TRUE(a.isArray());
    EXPECT_EQ(a.size(), 0u);
}

TEST(AcJsonFuzz, VeryLargeNumber)
{
    auto val = parseJson("9999999999999999999");
    if (val.has_value())
    {
        EXPECT_TRUE(val->isNumber());
    }
}

TEST(AcJsonFuzz, NegativeZero)
{
    auto val = parseJson("-0");
    if (val.has_value())
    {
        EXPECT_TRUE(val->isNumber());
    }
}

TEST(AcJsonFuzz, FloatingPoint)
{
    auto val = parseJson("3.14159");
    if (val.has_value())
    {
        EXPECT_TRUE(val->isNumber());
    }
}

TEST(AcJsonFuzz, ScientificNotation)
{
    auto val = parseJson("1e10");
    if (val.has_value())
    {
        EXPECT_TRUE(val->isNumber());
    }
}
