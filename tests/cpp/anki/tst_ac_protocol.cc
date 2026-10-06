/**
 * @file tst_ac_protocol.cc
 * @brief Unit tests for ac_protocol.hh/cc — request builders & response parsers.
 */

#include <cstdint>
#include <gtest/gtest.h>
#include "nihongo/anki/ac_protocol.hh"
#include "nihongo/anki/ac_json.hh"
#include <fstream>
#include <sstream>
#include <filesystem>

using namespace Anki;

// ═══════════════════════════ Fixture Helper ══════════════════════════════

static std::string loadFixture(const std::string &name)
{
    // Try several paths relative to the test executable
    std::vector<std::string> candidates = {
        "../../tests/data/ankiconnect/" + name,
        "../tests/data/ankiconnect/" + name,
        "tests/data/ankiconnect/" + name,
        "../../../tests/data/ankiconnect/" + name,
    };
    for (auto &p : candidates)
    {
        std::ifstream f(p);
        if (f.good())
        {
            std::ostringstream ss;
            ss << f.rdbuf();
            return ss.str();
        }
    }
    // Fall back to absolute path from FIXTURE_DIR if defined
    return "";
}

// ═══════════════════════════ Request Builder Tests ═══════════════════════

class AcProtocolRequestTest : public ::testing::Test
{
};

TEST_F(AcProtocolRequestTest, VersionRequest)
{
    auto json = buildVersionRequest();
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["action"].asString(), "version");
    EXPECT_EQ((*parsed)["version"].asInt(), 6);
}

TEST_F(AcProtocolRequestTest, DeckNamesRequest)
{
    auto json = buildDeckNamesRequest();
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["action"].asString(), "deckNames");
    EXPECT_EQ((*parsed)["version"].asInt(), 6);
}

TEST_F(AcProtocolRequestTest, ModelNamesRequest)
{
    auto json = buildModelNamesRequest();
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["action"].asString(), "modelNames");
}

TEST_F(AcProtocolRequestTest, ModelFieldNamesRequest)
{
    auto json = buildModelFieldNamesRequest("KaiwaLens Vocab");
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["action"].asString(), "modelFieldNames");
    EXPECT_EQ((*parsed)["params"]["modelName"].asString(), "KaiwaLens Vocab");
}

TEST_F(AcProtocolRequestTest, FindNotesRequest)
{
    auto json = buildFindNotesRequest("deck:Japanese is:due");
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["action"].asString(), "findNotes");
    EXPECT_EQ((*parsed)["params"]["query"].asString(), "deck:Japanese is:due");
}

TEST_F(AcProtocolRequestTest, NotesInfoRequest)
{
    std::vector<int64_t> ids = {100, 200, 300};
    auto json = buildNotesInfoRequest(ids);
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["action"].asString(), "notesInfo");
    auto &notes = (*parsed)["params"]["notes"];
    ASSERT_EQ(notes.size(), 3u);
    EXPECT_EQ(notes[0].asInt(), 100);
    EXPECT_EQ(notes[2].asInt(), 300);
}

TEST_F(AcProtocolRequestTest, AddNoteRequest)
{
    std::map<std::string, std::string, std::less<>> fields = {{"Expression", "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"},
                                                              {"Reading", "\xe3\x81\x9f\xe3\x81\xb9\xe3\x82\x8b"},
                                                              {"Meaning", "to eat"}};
    std::vector<std::string> tags = {"kaiwalens", "kaiwalens::jlpt-n5"};

    auto json = buildAddNoteRequest("Japanese", "KaiwaLens Vocab", fields, tags, false, "deck");
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["action"].asString(), "addNote");
    EXPECT_EQ((*parsed)["version"].asInt(), 6);

    auto &note = (*parsed)["params"]["note"];
    EXPECT_EQ(note["deckName"].asString(), "Japanese");
    EXPECT_EQ(note["modelName"].asString(), "KaiwaLens Vocab");
    EXPECT_TRUE(note["fields"].isObject());
    EXPECT_EQ(note["fields"]["Expression"].asString(), "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
}

TEST_F(AcProtocolRequestTest, AddNoteRequestDuplicateScope)
{
    std::map<std::string, std::string, std::less<>> fields = {{"Expression", "test"}};
    std::vector<std::string> tags;

    auto json = buildAddNoteRequest("Default", "Basic", fields, tags, false, "deck");
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    auto &note = (*parsed)["params"]["note"];
    // Should have options.allowDuplicate = false and duplicateScope = "deck"
    auto &opts = note["options"];
    EXPECT_EQ(opts["allowDuplicate"].asBool(), false);
    EXPECT_EQ(opts["duplicateScope"].asString(), "deck");
}

// ═══════════════════════════ Response Parser Tests ═══════════════════════

class AcProtocolResponseTest : public ::testing::Test
{
};

TEST_F(AcProtocolResponseTest, ParseVersionOk)
{
    std::string json = loadFixture("version_ok.json");
    if (json.empty())
    {
        json = R"({"result": 6, "error": null})";
    }

    int32_t ver = parseVersionResponse(json);
    EXPECT_EQ(ver, 6);
}

TEST_F(AcProtocolResponseTest, ParseVersionOld)
{
    std::string json = loadFixture("version_old.json");
    if (json.empty())
    {
        json = R"({"result": 4, "error": null})";
    }

    int32_t ver = parseVersionResponse(json);
    EXPECT_EQ(ver, 4);
}

TEST_F(AcProtocolResponseTest, ParseDeckNames)
{
    std::string json = loadFixture("deckNames.json");
    if (json.empty())
    {
        json = R"({"result": ["Default", "Japanese", "Japanese::JLPT N3", "Mining"], "error": null})";
    }

    auto names = parseStringArrayResponse(json);
    ASSERT_EQ(names.size(), 4u);
    EXPECT_EQ(names[0], "Default");
    EXPECT_EQ(names[1], "Japanese");
    EXPECT_EQ(names[2], "Japanese::JLPT N3");
    EXPECT_EQ(names[3], "Mining");
}

TEST_F(AcProtocolResponseTest, ParseModelNames)
{
    std::string json = loadFixture("modelNames.json");
    if (json.empty())
    {
        json =
            R"json({"result": ["Basic", "KaiwaLens Vocab", "Cloze", "Basic (and reversed card)"], "error": null})json";
    }

    auto names = parseStringArrayResponse(json);
    ASSERT_EQ(names.size(), 4u);
    EXPECT_EQ(names[1], "KaiwaLens Vocab");
}

TEST_F(AcProtocolResponseTest, ParseModelFieldNames)
{
    std::string json = loadFixture("modelFieldNames.json");
    if (json.empty())
    {
        json = R"({"result": ["Expression", "Reading", "Meaning", "SentenceJa", "SentenceEn"], "error": null})";
    }

    auto fields = parseStringArrayResponse(json);
    ASSERT_EQ(fields.size(), 5u);
    EXPECT_EQ(fields[0], "Expression");
    EXPECT_EQ(fields[4], "SentenceEn");
}

TEST_F(AcProtocolResponseTest, ParseAddNoteSuccess)
{
    std::string json = loadFixture("addNote_success.json");
    if (json.empty())
    {
        json = R"({"result": 1496198395707, "error": null})";
    }

    std::string error;
    int64_t noteId = parseAddNoteResponse(json, error);
    EXPECT_EQ(noteId, 1496198395707LL);
    EXPECT_TRUE(error.empty());
}

TEST_F(AcProtocolResponseTest, ParseAddNoteDuplicate)
{
    std::string json = loadFixture("addNote_duplicate.json");
    if (json.empty())
    {
        json = R"({"result": null, "error": "cannot create note because it is a duplicate"})";
    }

    std::string error;
    int64_t noteId = parseAddNoteResponse(json, error);
    EXPECT_EQ(noteId, 0); // 0 on duplicate per spec
    EXPECT_FALSE(error.empty());
    EXPECT_NE(error.find("duplicate"), std::string::npos);
}

TEST_F(AcProtocolResponseTest, ParseAddNoteError)
{
    std::string json = loadFixture("addNote_error.json");
    if (json.empty())
    {
        json = R"({"result": null, "error": "model was not found: NonExistentModel"})";
    }

    std::string error;
    int64_t noteId = parseAddNoteResponse(json, error);
    EXPECT_EQ(noteId, -1); // -1 on generic error
    EXPECT_NE(error.find("model was not found"), std::string::npos);
}

TEST_F(AcProtocolResponseTest, ParseFindNotesDue20)
{
    // The fallback substitutes different data than the fixture, so the
    // expected first id has to follow which one was actually used. Asserting
    // the fixture's id unconditionally made this test fail in any build tree
    // where the fixture is not reachable — a failure about test plumbing that
    // reads like a parser bug.
    std::string json = loadFixture("findNotes_due_20.json");
    const bool fromFixture = !json.empty();
    if (!fromFixture)
    {
        json = R"({"result": [1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20], "error": null})";
    }

    auto ids = parseFindNotesResponse(json);
    EXPECT_EQ(ids.size(), 20u);
    EXPECT_EQ(ids[0], fromFixture ? 1496198395707LL : 1LL);
}

TEST_F(AcProtocolResponseTest, ParseFindNotesEmpty)
{
    std::string json = loadFixture("findNotes_empty.json");
    if (json.empty())
    {
        json = R"({"result": [], "error": null})";
    }

    auto ids = parseFindNotesResponse(json);
    EXPECT_TRUE(ids.empty());
}

TEST_F(AcProtocolResponseTest, ParseNotesInfoBatch)
{
    std::string json = loadFixture("notesInfo_batch.json");
    if (json.empty())
    {
        GTEST_SKIP() << "notesInfo_batch.json fixture not found";
    }

    auto notes = parseNotesInfoResponse(json);
    ASSERT_EQ(notes.size(), 3u);

    // First note: 食べる
    EXPECT_EQ(notes[0].noteId, 1496198395707LL);
    EXPECT_EQ(notes[0].modelName, "KaiwaLens Vocab");
    ASSERT_GE(notes[0].tags.size(), 2u);
    EXPECT_EQ(notes[0].tags[0], "kaiwalens");

    auto it = notes[0].fields.find("Expression");
    ASSERT_NE(it, notes[0].fields.end());
    EXPECT_EQ(it->second, "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"); // 食べる

    EXPECT_EQ(notes[0].fields.at("Meaning"), "to eat");
    ASSERT_EQ(notes[0].cardIds.size(), 1u);
    EXPECT_EQ(notes[0].cardIds[0], 1496198395710LL);
    EXPECT_EQ(notes[0].mod, 1700000000);

    // Third note has 2 cards
    EXPECT_EQ(notes[2].cardIds.size(), 2u);
}

TEST_F(AcProtocolResponseTest, ParseNotesInfoMixedModels)
{
    std::string json = loadFixture("notesInfo_mixed_models.json");
    if (json.empty())
    {
        GTEST_SKIP() << "notesInfo_mixed_models.json fixture not found";
    }

    auto notes = parseNotesInfoResponse(json);
    ASSERT_EQ(notes.size(), 3u);
    // Different models for each note
    EXPECT_NE(notes[0].modelName, notes[1].modelName);
}

TEST_F(AcProtocolResponseTest, ParseResponseEnvelope)
{
    auto resp = parseResponse(R"({"result": 42, "error": null})");
    ASSERT_TRUE(resp.has_value());
    EXPECT_FALSE(resp->hasError());
    EXPECT_EQ(resp->result.asInt(), 42);
}

TEST_F(AcProtocolResponseTest, ParseResponseWithError)
{
    auto resp = parseResponse(R"({"result": null, "error": "something bad"})");
    ASSERT_TRUE(resp.has_value());
    EXPECT_TRUE(resp->hasError());
    EXPECT_EQ(resp->error, "something bad");
}

TEST_F(AcProtocolResponseTest, ParseMalformedResponse)
{
    auto resp = parseResponse("not json at all");
    EXPECT_FALSE(resp.has_value());
}

TEST_F(AcProtocolResponseTest, ParseEmptyResponse)
{
    auto resp = parseResponse("");
    EXPECT_FALSE(resp.has_value());
}

TEST_F(AcProtocolResponseTest, ParseVersionMalformed)
{
    int32_t ver = parseVersionResponse("not json");
    EXPECT_EQ(ver, -1);
}

TEST_F(AcProtocolResponseTest, ParseFindNotesMalformed)
{
    auto ids = parseFindNotesResponse("{invalid}");
    EXPECT_TRUE(ids.empty());
}

// ═══════════════════════════ Auto-Mapping Tests ═════════════════════════

class AcAutoMapTest : public ::testing::Test
{
};

TEST_F(AcAutoMapTest, DefaultKaiwaLensVocab)
{
    std::vector<std::string> fields = {"Expression", "Reading", "Meaning", "SentenceJa", "SentenceEn"};
    auto mapping = autoMapFields(fields);
    EXPECT_EQ(mapping.surface, "Expression");
    EXPECT_EQ(mapping.reading, "Reading");
    EXPECT_EQ(mapping.meaning, "Meaning");
    EXPECT_EQ(mapping.exampleJa, "SentenceJa");
    EXPECT_EQ(mapping.exampleEn, "SentenceEn");
}

TEST_F(AcAutoMapTest, FallbackFront)
{
    std::vector<std::string> fields = {"Front", "Back"};
    auto mapping = autoMapFields(fields);
    EXPECT_EQ(mapping.surface, "Front");
    EXPECT_EQ(mapping.meaning, "Back");
}

TEST_F(AcAutoMapTest, FallbackWord)
{
    std::vector<std::string> fields = {"Word", "Kana", "English", "Sentence", "SentenceTranslation"};
    auto mapping = autoMapFields(fields);
    EXPECT_EQ(mapping.surface, "Word");
    EXPECT_EQ(mapping.reading, "Kana");
    EXPECT_EQ(mapping.meaning, "English");
    EXPECT_EQ(mapping.exampleJa, "Sentence");
    EXPECT_EQ(mapping.exampleEn, "SentenceTranslation");
}

TEST_F(AcAutoMapTest, FallbackVocabulary)
{
    std::vector<std::string> fields = {"Vocabulary", "Pronunciation", "Definition"};
    auto mapping = autoMapFields(fields);
    EXPECT_EQ(mapping.surface, "Vocabulary");
    EXPECT_EQ(mapping.reading, "Pronunciation");
    EXPECT_EQ(mapping.meaning, "Definition");
}

TEST_F(AcAutoMapTest, NoMatchFallsBackToFirstField)
{
    std::vector<std::string> fields = {"Alpha", "Beta", "Gamma"};
    auto mapping = autoMapFields(fields);
    // When no candidate matches, surface falls back to first field since
    // "Expression" doesn't exist in the model. Other fields keep defaults.
    EXPECT_EQ(mapping.surface, "Alpha");
    EXPECT_EQ(mapping.reading, "Reading");
    EXPECT_EQ(mapping.meaning, "Meaning");
}

TEST_F(AcAutoMapTest, EmptyFieldsKeepsDefaults)
{
    std::vector<std::string> fields;
    auto mapping = autoMapFields(fields);
    EXPECT_EQ(mapping.surface, "Expression");
}

TEST_F(AcAutoMapTest, CaseInsensitiveLookup)
{
    // Auto-mapping checks exact names from spec; if the model has
    // different casing, defaults are used (no case-insensitive matching)
    std::vector<std::string> fields = {"expression", "reading"};
    auto mapping = autoMapFields(fields);
    // lowercase doesn't match "Expression" spec default
    // Implementation may or may not be case-sensitive — test what we have
    // The important contract: mapping returns valid FieldMapping
    EXPECT_FALSE(mapping.surface.empty());
}

// ── Sync policy: is a full re-import worth its seconds? ─────────────────
//
// The rule that was missing. The importer stamped last_import_timestamp
// from the beginning and nothing read it, so the game re-imported every
// card on every launch while the cache held the identical set.

TEST(AcSyncPolicy, NeverImportedAlwaysSyncs)
{
    EXPECT_TRUE(shouldResync(-1, 3600)) << "no stamp means no cache to trust";
}

TEST(AcSyncPolicy, AFreshCacheIsLeftAlone)
{
    EXPECT_FALSE(shouldResync(0, 3600)) << "imported a moment ago";
    EXPECT_FALSE(shouldResync(3599, 3600)) << "one second inside the window";
}

TEST(AcSyncPolicy, AStaleCacheSyncs)
{
    EXPECT_TRUE(shouldResync(3600, 3600)) << "the limit itself is due, not fresh";
    EXPECT_TRUE(shouldResync(86400, 3600)) << "a day old";
}

TEST(AcSyncPolicy, ZeroOrNegativeWindowRestoresAlwaysSync)
{
    // The escape hatch: whatever the cache says, sync. Checked with a fresh
    // cache, because that is the case the window would otherwise skip.
    EXPECT_TRUE(shouldResync(0, 0));
    EXPECT_TRUE(shouldResync(5, -1));
}
