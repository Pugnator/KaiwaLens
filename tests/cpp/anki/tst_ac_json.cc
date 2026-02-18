/**
 * @file tst_ac_json.cc
 * @brief Unit tests for ac_json.hpp/cc — JSON builder and parser.
 */

#include <gtest/gtest.h>
#include "nihongo/anki/ac_json.hpp"

using namespace Anki;

// ═══════════════════════════ Builder Tests ════════════════════════════════

class AcJsonBuilderTest : public ::testing::Test
{
};

TEST_F(AcJsonBuilderTest, EmptyObject)
{
    JsonBuilder b;
    b.beginObject().endObject();
    EXPECT_EQ(b.str(), "{}");
}

TEST_F(AcJsonBuilderTest, SimpleKeyValue)
{
    JsonBuilder b;
    b.beginObject().kv("action", "version").kv("version", 6).endObject();
    // Should produce {"action":"version","version":6}
    auto parsed = parseJson(b.str());
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->operator[]("action").asString(), "version");
    EXPECT_EQ(parsed->operator[]("version").asInt(), 6);
}

TEST_F(AcJsonBuilderTest, NestedObjects)
{
    JsonBuilder b;
    b.beginObject()
        .kv("action", "addNote")
        .kv("version", 6)
        .key("params")
        .beginObject()
        .key("note")
        .beginObject()
        .kv("deckName", "Japanese")
        .kv("modelName", "KaiwaLens Vocab")
        .endObject()
        .endObject()
        .endObject();

    auto parsed = parseJson(b.str());
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->operator[]("action").asString(), "addNote");
    EXPECT_TRUE(parsed->operator[]("params").isObject());
    EXPECT_EQ(parsed->operator[]("params")["note"]["deckName"].asString(), "Japanese");
}

TEST_F(AcJsonBuilderTest, ArrayOfIntegers)
{
    JsonBuilder b;
    b.beginObject()
        .key("notes")
        .beginArray()
        .value(int64_t(1234567890))
        .value(int64_t(9876543210))
        .endArray()
        .endObject();

    auto parsed = parseJson(b.str());
    ASSERT_TRUE(parsed.has_value());
    auto &arr = parsed->operator[]("notes");
    ASSERT_TRUE(arr.isArray());
    ASSERT_EQ(arr.size(), 2u);
    EXPECT_EQ(arr[0].asInt(), 1234567890);
    EXPECT_EQ(arr[1].asInt(), 9876543210);
}

TEST_F(AcJsonBuilderTest, BoolAndNull)
{
    JsonBuilder b;
    b.beginObject()
        .kv("flag", true)
        .kv("disabled", false)
        .kvNull("nothing")
        .endObject();

    auto parsed = parseJson(b.str());
    ASSERT_TRUE(parsed.has_value());
    EXPECT_TRUE(parsed->operator[]("flag").asBool());
    EXPECT_FALSE(parsed->operator[]("disabled").asBool());
    EXPECT_TRUE(parsed->operator[]("nothing").isNull());
}

TEST_F(AcJsonBuilderTest, FieldsMap)
{
    // Simulates addNote fields structure
    JsonBuilder b;
    b.beginObject()
        .key("fields")
        .beginObject()
        .key("Expression")
        .beginObject()
        .kv("value", "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b") // 食べる
        .kv("order", 0)
        .endObject()
        .key("Reading")
        .beginObject()
        .kv("value", "\xe3\x81\x9f\xe3\x81\xb9\xe3\x82\x8b") // たべる
        .kv("order", 1)
        .endObject()
        .endObject()
        .endObject();

    auto parsed = parseJson(b.str());
    ASSERT_TRUE(parsed.has_value());
    auto &fields = parsed->operator[]("fields");
    EXPECT_TRUE(fields.isObject());
    EXPECT_EQ(fields["Expression"]["value"].asString(),
              "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
}

TEST_F(AcJsonBuilderTest, Clear)
{
    JsonBuilder b;
    b.beginObject().kv("x", 1).endObject();
    EXPECT_FALSE(b.str().empty());

    b.clear();
    EXPECT_TRUE(b.str().empty());

    b.beginObject().kv("y", 2).endObject();
    auto parsed = parseJson(b.str());
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->operator[]("y").asInt(), 2);
    EXPECT_FALSE(parsed->has("x"));
}

TEST_F(AcJsonBuilderTest, EscapedStrings)
{
    JsonBuilder b;
    b.beginObject()
        .kv("path", "C:\\Users\\test\\file.txt")
        .kv("quote", "He said \"hello\"")
        .kv("tab", "col1\tcol2")
        .kv("newline", "line1\nline2")
        .endObject();

    auto parsed = parseJson(b.str());
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->operator[]("path").asString(), "C:\\Users\\test\\file.txt");
    EXPECT_EQ(parsed->operator[]("quote").asString(), "He said \"hello\"");
    EXPECT_EQ(parsed->operator[]("tab").asString(), "col1\tcol2");
    EXPECT_EQ(parsed->operator[]("newline").asString(), "line1\nline2");
}

TEST_F(AcJsonBuilderTest, EmptyArray)
{
    JsonBuilder b;
    b.beginObject().key("items").beginArray().endArray().endObject();

    auto parsed = parseJson(b.str());
    ASSERT_TRUE(parsed.has_value());
    EXPECT_TRUE(parsed->operator[]("items").isArray());
    EXPECT_EQ(parsed->operator[]("items").size(), 0u);
}

// ═══════════════════════════ Parser Tests ═════════════════════════════════

class AcJsonParserTest : public ::testing::Test
{
};

TEST_F(AcJsonParserTest, ParseNull)
{
    auto v = parseJson("null");
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(v->isNull());
}

TEST_F(AcJsonParserTest, ParseBoolTrue)
{
    auto v = parseJson("true");
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(v->isBool());
    EXPECT_TRUE(v->asBool());
}

TEST_F(AcJsonParserTest, ParseBoolFalse)
{
    auto v = parseJson("false");
    ASSERT_TRUE(v.has_value());
    EXPECT_FALSE(v->asBool());
}

TEST_F(AcJsonParserTest, ParseInteger)
{
    auto v = parseJson("42");
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(v->isNumber());
    EXPECT_EQ(v->asInt(), 42);
}

TEST_F(AcJsonParserTest, ParseNegativeNumber)
{
    auto v = parseJson("-123");
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(v->asInt(), -123);
}

TEST_F(AcJsonParserTest, ParseLargeInt64)
{
    // AnkiConnect note IDs can be large
    auto v = parseJson("1640345678123");
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(v->asInt(), 1640345678123LL);
}

TEST_F(AcJsonParserTest, ParseString)
{
    auto v = parseJson("\"hello world\"");
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(v->isString());
    EXPECT_EQ(v->asString(), "hello world");
}

TEST_F(AcJsonParserTest, ParseEscapedString)
{
    auto v = parseJson(R"("line1\nline2\t\"quoted\"")");
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(v->asString(), "line1\nline2\t\"quoted\"");
}

TEST_F(AcJsonParserTest, ParseUnicodeEscape)
{
    // \u305F = た
    auto v = parseJson(R"("\u305F")");
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(v->asString(), "\xe3\x81\x9f"); // UTF-8 for た
}

TEST_F(AcJsonParserTest, ParseEmptyObject)
{
    auto v = parseJson("{}");
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(v->isObject());
    EXPECT_EQ(v->size(), 0u);
}

TEST_F(AcJsonParserTest, ParseEmptyArray)
{
    auto v = parseJson("[]");
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(v->isArray());
    EXPECT_EQ(v->size(), 0u);
}

TEST_F(AcJsonParserTest, ParseAnkiConnectEnvelope)
{
    auto v = parseJson(R"({"result": 6, "error": null})");
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(v->operator[]("result").asInt(), 6);
    EXPECT_TRUE(v->operator[]("error").isNull());
}

TEST_F(AcJsonParserTest, ParseAnkiConnectErrorEnvelope)
{
    auto v = parseJson(R"({"result": null, "error": "model was not found"})");
    ASSERT_TRUE(v.has_value());
    EXPECT_TRUE(v->operator[]("result").isNull());
    EXPECT_EQ(v->operator[]("error").asString(), "model was not found");
}

TEST_F(AcJsonParserTest, ParseArrayOfInts)
{
    auto v = parseJson("[1,2,3,4,5]");
    ASSERT_TRUE(v.has_value());
    ASSERT_EQ(v->size(), 5u);
    EXPECT_EQ((*v)[0].asInt(), 1);
    EXPECT_EQ((*v)[4].asInt(), 5);
}

TEST_F(AcJsonParserTest, ParseNestedObject)
{
    auto v = parseJson(R"({"result": [{"noteId": 123, "tags": ["tag1", "tag2"]}], "error": null})");
    ASSERT_TRUE(v.has_value());
    auto &result = v->operator[]("result");
    ASSERT_TRUE(result.isArray());
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0]["noteId"].asInt(), 123);
    auto &tags = result[0]["tags"];
    ASSERT_EQ(tags.size(), 2u);
    EXPECT_EQ(tags[0].asString(), "tag1");
}

TEST_F(AcJsonParserTest, ParseEmptyString)
{
    auto v = parseJson("");
    EXPECT_FALSE(v.has_value());
}

TEST_F(AcJsonParserTest, ParseMalformedJSON)
{
    EXPECT_FALSE(parseJson("{invalid}").has_value());
    EXPECT_FALSE(parseJson("{\"key\":}").has_value());
    EXPECT_FALSE(parseJson("[1, 2,]").has_value());
}

TEST_F(AcJsonParserTest, ParseWhitespace)
{
    auto v = parseJson("  { \"a\" : 1 , \"b\" : 2 }  ");
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(v->operator[]("a").asInt(), 1);
    EXPECT_EQ(v->operator[]("b").asInt(), 2);
}

TEST_F(AcJsonParserTest, ParseNotesInfoFields)
{
    // Simulates a portion of notesInfo response with nested fields
    std::string json = R"({
        "result": [{
            "noteId": 1640345678123,
            "modelName": "KaiwaLens Vocab",
            "tags": ["kaiwalens", "JLPT_N3"],
            "fields": {
                "Expression": {"value": "\u98df\u3079\u308b", "order": 0},
                "Reading": {"value": "\u305f\u3079\u308b", "order": 1},
                "Meaning": {"value": "to eat", "order": 2}
            },
            "cards": [1640345678124],
            "mod": 1640345678
        }],
        "error": null
    })";

    auto v = parseJson(json);
    ASSERT_TRUE(v.has_value());
    auto &r = v->operator[]("result");
    ASSERT_TRUE(r.isArray());
    ASSERT_EQ(r.size(), 1u);
    auto &note = r[0];
    EXPECT_EQ(note["noteId"].asInt(), 1640345678123LL);
    EXPECT_EQ(note["modelName"].asString(), "KaiwaLens Vocab");
    auto &fields = note["fields"];
    EXPECT_EQ(fields["Expression"]["value"].asString(),
              "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"); // 食べる
}

// ═══════════════════════ JsonValue Construction Tests ═════════════════════

TEST(JsonValueTest, DefaultIsNull)
{
    JsonValue v;
    EXPECT_TRUE(v.isNull());
}

TEST(JsonValueTest, BoolValue)
{
    JsonValue v(true);
    EXPECT_TRUE(v.isBool());
    EXPECT_TRUE(v.asBool());
}

TEST(JsonValueTest, IntValue)
{
    JsonValue v(int64_t(42));
    EXPECT_TRUE(v.isNumber());
    EXPECT_EQ(v.asInt(), 42);
}

TEST(JsonValueTest, StringValue)
{
    JsonValue v(std::string("test"));
    EXPECT_TRUE(v.isString());
    EXPECT_EQ(v.asString(), "test");
}

TEST(JsonValueTest, ArrayPushBack)
{
    auto arr = JsonValue::array();
    arr.push_back(JsonValue(int64_t(1)));
    arr.push_back(JsonValue(int64_t(2)));
    EXPECT_TRUE(arr.isArray());
    EXPECT_EQ(arr.size(), 2u);
    EXPECT_EQ(arr[0].asInt(), 1);
}

TEST(JsonValueTest, ObjectSet)
{
    auto obj = JsonValue::object();
    obj.set("key", JsonValue(std::string("val")));
    EXPECT_TRUE(obj.isObject());
    EXPECT_TRUE(obj.has("key"));
    EXPECT_FALSE(obj.has("missing"));
    EXPECT_EQ(obj["key"].asString(), "val");
}

TEST(JsonValueTest, MissingKeyReturnsNull)
{
    auto obj = JsonValue::object();
    EXPECT_TRUE(obj["nonexistent"].isNull());
}

TEST(JsonValueTest, OutOfBoundsReturnsNull)
{
    auto arr = JsonValue::array();
    EXPECT_TRUE(arr[999].isNull());
}
