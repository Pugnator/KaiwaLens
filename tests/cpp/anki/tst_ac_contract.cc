/**
 * @file tst_ac_contract.cc
 * @brief Contract tests — verify protocol parsers against fixture JSON files.
 *
 * Tests both the add-note flow (US1) and the import flow (US2) by loading
 * fixture files and verifying parsed output matches expected values.
 */

#include <gtest/gtest.h>
#include "nihongo/anki/ac_protocol.hpp"
#include "nihongo/anki/ac_json.hpp"
#include <fstream>
#include <sstream>
#include <filesystem>
#include <set>

using namespace Anki;

// ═══════════════════════════ Fixture Helper ══════════════════════════════

static std::string loadFixture(const std::string &name)
{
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
    return "";
}

// ═══════════════════════════ US1: addNote Contract ══════════════════════

class AcAddNoteContractTest : public ::testing::Test
{
};

TEST_F(AcAddNoteContractTest, SuccessFixtureProducesCorrectResult)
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

TEST_F(AcAddNoteContractTest, DuplicateFixtureProducesDuplicateResult)
{
    std::string json = loadFixture("addNote_duplicate.json");
    if (json.empty())
    {
        json = R"({"result": null, "error": "cannot create note because it is a duplicate"})";
    }

    std::string error;
    int64_t noteId = parseAddNoteResponse(json, error);
    EXPECT_EQ(noteId, 0); // 0 signals duplicate
    EXPECT_NE(error.find("duplicate"), std::string::npos);
}

TEST_F(AcAddNoteContractTest, ErrorFixtureProducesErrorResult)
{
    std::string json = loadFixture("addNote_error.json");
    if (json.empty())
    {
        json = R"({"result": null, "error": "model was not found: NonExistentModel"})";
    }

    std::string error;
    int64_t noteId = parseAddNoteResponse(json, error);
    EXPECT_EQ(noteId, -1); // -1 signals error
    EXPECT_NE(error.find("model was not found"), std::string::npos);
}

TEST_F(AcAddNoteContractTest, RequestBuilderMatchesExpectedShape)
{
    std::map<std::string, std::string, std::less<>> fields = {
        {"Expression", "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"},
        {"Reading", "\xe3\x81\x9f\xe3\x81\xb9\xe3\x82\x8b"},
        {"Meaning", "to eat"},
        {"SentenceJa", "\xe6\xaf\x8e\xe6\x97\xa5\xe6\x9c\x9d\xe3\x81\x94\xe3\x81\xaf\xe3\x82\x93\xe3\x82\x92\xe9\xa3"
                       "\x9f\xe3\x81\xb9\xe3\x82\x8b\xe3\x80\x82"},
        {"SentenceEn", "I eat breakfast every day."}};
    std::vector<std::string> tags = {"kaiwalens", "kaiwalens::jlpt-n5"};

    auto json = buildAddNoteRequest("Japanese", "KaiwaLens Vocab", fields, tags, false, "deck");
    auto parsed = parseJson(json);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["action"].asString(), "addNote");
    EXPECT_EQ((*parsed)["version"].asInt(), 6);

    auto &note = (*parsed)["params"]["note"];
    EXPECT_EQ(note["deckName"].asString(), "Japanese");
    EXPECT_EQ(note["modelName"].asString(), "KaiwaLens Vocab");

    auto &f = note["fields"];
    EXPECT_EQ(f["Expression"].asString(), "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
    EXPECT_EQ(f["Reading"].asString(), "\xe3\x81\x9f\xe3\x81\xb9\xe3\x82\x8b");
    EXPECT_EQ(f["Meaning"].asString(), "to eat");

    auto &t = note["tags"];
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].asString(), "kaiwalens");
    EXPECT_EQ(t[1].asString(), "kaiwalens::jlpt-n5");
}

// ═══════════════════════════ US2: Import Contract ═══════════════════════

class AcImportContractTest : public ::testing::Test
{
};

TEST_F(AcImportContractTest, FindNotesFixtureReturns20Ids)
{
    std::string json = loadFixture("findNotes_due_20.json");
    if (json.empty())
    {
        GTEST_SKIP() << "findNotes_due_20.json fixture not found";
    }

    auto ids = parseFindNotesResponse(json);
    EXPECT_EQ(ids.size(), 20u);
    // First ID from fixture
    EXPECT_EQ(ids[0], 1496198395707LL);
    // Last ID
    EXPECT_EQ(ids[19], 1496198395726LL);
}

TEST_F(AcImportContractTest, FindNotesEmptyReturnsEmptyArray)
{
    std::string json = loadFixture("findNotes_empty.json");
    if (json.empty())
    {
        json = R"({"result": [], "error": null})";
    }

    auto ids = parseFindNotesResponse(json);
    EXPECT_TRUE(ids.empty());
}

TEST_F(AcImportContractTest, NotesInfoBatchProducesCorrectStructs)
{
    std::string json = loadFixture("notesInfo_batch.json");
    if (json.empty())
    {
        GTEST_SKIP() << "notesInfo_batch.json fixture not found";
    }

    auto notes = parseNotesInfoResponse(json);
    ASSERT_EQ(notes.size(), 3u);

    // Note 0: 食べる
    EXPECT_EQ(notes[0].noteId, 1496198395707LL);
    EXPECT_EQ(notes[0].modelName, "KaiwaLens Vocab");
    EXPECT_EQ(notes[0].fields.at("Expression"), "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
    EXPECT_EQ(notes[0].fields.at("Reading"), "\xe3\x81\x9f\xe3\x81\xb9\xe3\x82\x8b");
    EXPECT_EQ(notes[0].fields.at("Meaning"), "to eat");
    EXPECT_EQ(notes[0].fields.at("SentenceJa"), "\xe6\xaf\x8e\xe6\x97\xa5\xe6\x9c\x9d\xe3\x81\x94\xe3\x81\xaf"
                                                "\xe3\x82\x93\xe3\x82\x92\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"
                                                "\xe3\x80\x82");
    EXPECT_EQ(notes[0].fields.at("SentenceEn"), "I eat breakfast every day.");
    EXPECT_EQ(notes[0].mod, 1700000000);
    ASSERT_EQ(notes[0].cardIds.size(), 1u);
    EXPECT_GE(notes[0].tags.size(), 2u);
    EXPECT_EQ(notes[0].tags[0], "kaiwalens");

    // Note 1: 飲む
    EXPECT_EQ(notes[1].noteId, 1496198395708LL);
    EXPECT_EQ(notes[1].fields.at("Expression"), "\xe9\xa3\xb2\xe3\x82\x80");
    EXPECT_EQ(notes[1].fields.at("Meaning"), "to drink");

    // Note 2: 見る (has 2 cards)
    EXPECT_EQ(notes[2].noteId, 1496198395709LL);
    EXPECT_EQ(notes[2].cardIds.size(), 2u);
}

TEST_F(AcImportContractTest, NotesInfoMixedModelsAllParsed)
{
    std::string json = loadFixture("notesInfo_mixed_models.json");
    if (json.empty())
    {
        GTEST_SKIP() << "notesInfo_mixed_models.json fixture not found";
    }

    auto notes = parseNotesInfoResponse(json);
    ASSERT_EQ(notes.size(), 3u);
    // Each note should have a different model
    std::set<std::string> models;
    for (auto &n : notes)
    {
        models.insert(n.modelName);
    }
    EXPECT_EQ(models.size(), 3u);
}

TEST_F(AcImportContractTest, NotesInfoEmptyFieldsHandled)
{
    std::string json = loadFixture("notesInfo_empty_fields.json");
    if (json.empty())
    {
        GTEST_SKIP() << "notesInfo_empty_fields.json fixture not found";
    }

    auto notes = parseNotesInfoResponse(json);
    ASSERT_EQ(notes.size(), 2u);
    // Some fields may be empty strings — should still parse without error
    for (auto &n : notes)
    {
        EXPECT_GT(n.noteId, 0);
    }
}
