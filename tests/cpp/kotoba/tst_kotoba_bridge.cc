/**
 * @file tst_kotoba_bridge.cc
 * @brief The mobile C ABI, exercised on the desktop (#370).
 *
 * The point of a narrow bridge is that the contract Android and iOS will
 * depend on can be verified in CI, on a machine with no phone attached.
 * These tests use ONLY the C functions — if they pass, a Kotlin or Swift
 * caller doing the same sequence gets the same results.
 *
 * Needs a corpus: set KAIWA_GAME_CORPUS to one built with
 * `kaiwa_cli --make-game-corpus`, or the installed corpus is used.
 */

#include <nihongo/kotoba_bridge.h>
#include <settings/manager.hpp>
#include "../dict_requirements.hpp"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <string>

namespace
{
std::string corpusForTest()
{
    if (const char *env = std::getenv("KAIWA_GAME_CORPUS"); env != nullptr && std::filesystem::exists(env))
    {
        return env;
    }
    return Settings::getMainDatabasePath();
}

/// Substring check — the snapshot is JSON, and these tests care that the
/// keys and values are present, not about a particular field order.
bool contains(const char *haystack, const std::string &needle)
{
    return std::string(haystack).find(needle) != std::string::npos;
}

class BridgeTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Jlpt, KaiwaTest::Dict::Tatoeba);
        const auto dataDir = (std::filesystem::temp_directory_path() / "kaiwa_bridge_test").string();
        std::filesystem::create_directories(dataDir);
        const auto corpus = corpusForTest();
        // kb_init is idempotent by design — a phone opens one corpus for the
        // life of the process — so on the second and later tests it returns
        // before applying anything. Pin the paths here so these tests use the
        // corpus they asked for no matter what ran before them in the suite.
        Settings::setDatabasePathOverrides(corpus, dataDir);
        ASSERT_EQ(kb_init(dataDir.c_str(), corpus.c_str()), KB_OK) << kb_last_error();
        // No level filter on purpose. These tests are about the ABI — JSON
        // in, engine call, JSON out — and pinning N5 would make them depend
        // on how many N5 sentences a given corpus happens to hold, which is
        // GameCorpus.EveryModeStartsARound's question, not this one.
        ASSERT_EQ(kb_command(R"({"cmd":"setFilter","source":"Dictionary"})"), KB_OK) << kb_last_error();
    }
};
} // namespace

TEST_F(BridgeTest, SnapshotDescribesTheMenuBeforeAnyRound)
{
    ASSERT_EQ(kb_command(R"({"cmd":"returnToMenu"})"), KB_OK) << kb_last_error();
    const char *snap = kb_snapshot();
    ASSERT_NE(snap, nullptr);
    EXPECT_TRUE(contains(snap, "\"state\":\"Menu\"")) << snap;
    // The profile always rides along: a mobile menu shows level and streak
    // without asking a second question.
    EXPECT_TRUE(contains(snap, "\"profile\"")) << snap;
    EXPECT_TRUE(contains(snap, "\"level\"")) << snap;
}

TEST_F(BridgeTest, PlaysAClozeRoundThroughTheCApiAlone)
{
    // Sampling modes are allowed their retries, exactly as the UI allows
    // the player to press again.
    int status = KB_ERR_REFUSED;
    for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
    {
        status = kb_command(R"({"cmd":"startRound","mode":"Cloze"})");
    }
    ASSERT_EQ(status, KB_OK) << kb_last_error();

    const char *playing = kb_snapshot();
    EXPECT_TRUE(contains(playing, "\"state\":\"Playing\"")) << playing;
    EXPECT_TRUE(contains(playing, "\"mode\":\"Cloze\"")) << playing;
    EXPECT_TRUE(contains(playing, "\"blanked\"")) << playing;
    EXPECT_TRUE(contains(playing, "\"choices\"")) << playing;
    EXPECT_TRUE(contains(playing, "\"translation\"")) << playing;

    ASSERT_EQ(kb_command(R"({"cmd":"submitChoice","index":0})"), KB_OK) << kb_last_error();
    const char *result = kb_snapshot();
    EXPECT_TRUE(contains(result, "\"state\":\"RoundResult\"")) << result;
    // The answer and its provenance are only in the result snapshot.
    EXPECT_TRUE(contains(result, "\"sentence\"")) << result;
    EXPECT_TRUE(contains(result, "\"correctIndex\"")) << result;
}

TEST_F(BridgeTest, EveryModeRoundTripsAsJson)
{
    static constexpr const char *kModes[] = {"Classic",      "MeaningClue", "Crossword", "KanjiDuel", "KanjiForge",
                                             "SentenceBuilder", "PatternHunt", "Gairaigo",  "Cloze"};
    for (const char *mode : kModes)
    {
        const std::string command = std::string(R"({"cmd":"startRound","mode":")") + mode + R"("})";
        int status = KB_ERR_REFUSED;
        for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
        {
            status = kb_command(command.c_str());
        }
        EXPECT_EQ(status, KB_OK) << mode << ": " << kb_last_error();
        if (status == KB_OK)
        {
            const char *snap = kb_snapshot();
            EXPECT_TRUE(contains(snap, std::string("\"mode\":\"") + mode + "\"")) << snap;
            EXPECT_TRUE(contains(snap, "\"round\"")) << mode << " produced no round payload";
        }
        kb_command(R"({"cmd":"skipRound"})");
        kb_command(R"({"cmd":"returnToMenu"})");
    }
}

TEST_F(BridgeTest, RejectsNonsenseWithoutCrashing)
{
    EXPECT_EQ(kb_command("not json at all"), KB_ERR_BAD_ARGUMENT);
    EXPECT_EQ(kb_command(R"({"cmd":"noSuchCommand"})"), KB_ERR_BAD_ARGUMENT);
    EXPECT_EQ(kb_command(R"({"cmd":"startRound","mode":"Nonexistent"})"), KB_ERR_BAD_ARGUMENT);
    EXPECT_EQ(kb_command(nullptr), KB_ERR_BAD_ARGUMENT);
    EXPECT_STRNE(kb_last_error(), "");
    // Still usable afterwards — a bad command must not poison the engine.
    EXPECT_EQ(kb_command(R"({"cmd":"returnToMenu"})"), KB_OK) << kb_last_error();
}
