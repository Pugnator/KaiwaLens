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
#include <nihongo/kotoba_battle.hpp>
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
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    if (const char *env = std::getenv("KAIWA_GAME_CORPUS"); env != nullptr && std::filesystem::exists(env))
    {
        return env;
    }
    return Settings::getMainDatabasePath();
}

/// Set (or, with an empty value, clear) an environment variable the engine
/// reads. Used to name the random inputs a test depends on (#379).
void setEnv(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    if (value[0] == '\0')
    {
        unsetenv(name); // NOLINT(concurrency-mt-unsafe) test thread; nothing else reads the environment meanwhile
    }
    else
    {
        // NOLINTNEXTLINE(concurrency-mt-unsafe) test thread; nothing else reads the environment meanwhile
        setenv(name, value, 1);
    }
#endif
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
        // Kanji and KanjiVG are here because the bridge drives the Jukugo
        // game: Forge decomposes kanji and the board draws strokes, neither
        // of which exists without them. Omitting them turned a partial
        // corpus into four failures instead of four skips.
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Jlpt, KaiwaTest::Dict::Tatoeba,
                                 KaiwaTest::Dict::Kanji, KaiwaTest::Dict::KanjiVg);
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
    // Every choice-style mode, including the two from spec 021. A mode that
    // is missing here is a mode the phone cannot start, and that is exactly
    // how EveryModeStartsARound once omitted the newest mode for weeks.
    static constexpr const char *kModes[] = {"Classic",    "MeaningClue",     "Crossword",   "KanjiDuel",
                                             "KanjiForge", "SentenceBuilder", "PatternHunt", "Gairaigo",
                                             "Cloze",      "HomophoneDuel",   "Antonym"};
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

/**
 * Constitution V, enforced: while a round is being PLAYED, no snapshot in any
 * one-click mode carries the answer key. Cloze, Gairaigo and PatternHunt used
 * to serialise correctIndex from the first frame (spec 021, research R9); a
 * phone that can read the key can show it. The key appears only once the
 * round is decided, which the second half of this test confirms.
 */
TEST_F(BridgeTest, NoPlayingSnapshotCarriesTheKey)
{
    static constexpr const char *kChoiceModes[] = {"KanjiDuel", "PatternHunt",   "Gairaigo",
                                                   "Cloze",     "HomophoneDuel", "Antonym"};
    for (const char *mode : kChoiceModes)
    {
        const std::string command = std::string(R"({"cmd":"startRound","mode":")") + mode + R"("})";
        int status = KB_ERR_REFUSED;
        for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
        {
            status = kb_command(command.c_str());
        }
        if (status != KB_OK)
        {
            // A mode that cannot deal on this corpus is EveryModeRoundTripsAsJson's
            // business; here we only judge the snapshots of rounds that started.
            kb_command(R"({"cmd":"returnToMenu"})");
            continue;
        }
        const std::string playing = kb_snapshot();
        EXPECT_TRUE(contains(playing.c_str(), "\"state\":\"Playing\"")) << mode << ": " << playing;
        EXPECT_FALSE(contains(playing.c_str(), "\"correctIndex\""))
            << mode << " leaks the key while playing: " << playing;

        // After a pick the key may - and for the result screen must - appear.
        ASSERT_EQ(kb_command(R"({"cmd":"submitChoice","index":0})"), KB_OK) << mode << ": " << kb_last_error();
        const std::string result = kb_snapshot();
        EXPECT_TRUE(contains(result.c_str(), "\"correctIndex\"")) << mode << " result hides the key: " << result;
        kb_command(R"({"cmd":"returnToMenu"})");
    }
}

/**
 * The two modes whose answer is TEXT rather than an index, held to the same
 * rule (spec 021 research R9, decided 2026-09-05).
 *
 * Sentence Builder's `answer` is the complete sentence the player is being
 * asked to rebuild from the tiles beside it; Kanji Forge's `targetLiteral` is
 * the glyph they are being asked to build. Both went out on every frame. On
 * the desktop that was harmless - the shell is in-process and can call the
 * getter - so nothing on this machine could ever have caught it; it is the
 * phone client, the one consumer that reads the snapshot instead of the
 * engine, that the rule exists for.
 *
 * Forge's Recall variant is the deliberate exception, asserted here rather
 * than assumed: that screen SHOWS the kanji first and asks for it back from
 * memory, so there the target is the prompt and withholding it would break
 * the mode.
 */
TEST_F(BridgeTest, NoPlayingSnapshotCarriesTheAnswerText)
{
    auto &game = Kotoba::KotobaBattle::get();

    int status = KB_ERR_REFUSED;
    for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
    {
        status = kb_command(R"({"cmd":"startRound","mode":"SentenceBuilder"})");
    }
    if (status == KB_OK)
    {
        const std::string playing = kb_snapshot();
        EXPECT_TRUE(contains(playing.c_str(), "\"state\":\"Playing\"")) << playing;
        EXPECT_FALSE(contains(playing.c_str(), "\"answer\""))
            << "the sentence to rebuild is in its own snapshot: " << playing;
        // The shells need to tell one deal from the next; that identity must
        // come from somewhere that is not the answer.
        EXPECT_TRUE(contains(playing.c_str(), "\"roundId\"")) << playing;

        game.skipRound();
        EXPECT_TRUE(contains(kb_snapshot(), "\"answer\"")) << "the result screen must still teach the sentence";
        kb_command(R"({"cmd":"returnToMenu"})");
    }

    // Pick (screen mode 0): the glyph is the answer and must not be sent.
    game.setKanjiForgeScreenMode(0);
    status = KB_ERR_REFUSED;
    for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
    {
        status = kb_command(R"({"cmd":"startRound","mode":"KanjiForge"})");
    }
    if (status != KB_OK)
    {
        GTEST_SKIP() << "Kanji Forge cannot deal on this corpus: " << kb_last_error();
    }
    const std::string picking = kb_snapshot();
    EXPECT_FALSE(contains(picking.c_str(), "\"targetLiteral\""))
        << "the kanji to build is in its own snapshot: " << picking;
    game.skipRound();
    EXPECT_TRUE(contains(kb_snapshot(), "\"targetLiteral\"")) << "the result screen must still show the target";
    kb_command(R"({"cmd":"returnToMenu"})");

    // Recall (screen mode 2): the same field, deliberately present, because
    // the screen's whole design is to show the kanji and take it away.
    game.setKanjiForgeScreenMode(2);
    status = KB_ERR_REFUSED;
    for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
    {
        status = kb_command(R"({"cmd":"startRound","mode":"KanjiForge"})");
    }
    if (status == KB_OK)
    {
        EXPECT_TRUE(contains(kb_snapshot(), "\"targetLiteral\""))
            << "Recall shows the kanji before the build; withholding it breaks the mode";
        kb_command(R"({"cmd":"returnToMenu"})");
    }
    game.setKanjiForgeScreenMode(0);
}

/**
 * The crossword can be PLAYED through the C ABI: the snapshot describes
 * the grid without leaking answers, enterWord types a whole run, and
 * filling every run correctly ends the round. Solutions are read through
 * the engine directly - the test links it; a phone cannot - and fed back
 * through the bridge, so this exercises exactly the path Android uses.
 */
TEST_F(BridgeTest, SolvesACrosswordThroughEnterWord)
{
    int status = KB_ERR_REFUSED;
    for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
    {
        status = kb_command(R"({"cmd":"startRound","mode":"Crossword"})");
    }
    ASSERT_EQ(status, KB_OK) << kb_last_error();

    const char *playing = kb_snapshot();
    EXPECT_TRUE(contains(playing, "\"mask\"")) << playing;
    EXPECT_TRUE(contains(playing, "\"clues\"")) << playing;
    EXPECT_TRUE(contains(playing, "\"input\"")) << playing;
    // No spoilers while the round is live.
    EXPECT_FALSE(contains(playing, "\"solution\"")) << playing;

    auto &game = Kotoba::KotobaBattle::get();
    for (const auto &clue : game.getCrosswordClues())
    {
        std::string word;
        for (int i = 0; i < clue.length; ++i)
        {
            const int r = clue.row + (clue.direction == "Across" ? 0 : i);
            const int c = clue.col + (clue.direction == "Across" ? i : 0);
            word += game.getCrosswordCell(r, c);
        }
        const std::string command =
            std::string(R"({"cmd":"enterWord","clue":)") + std::to_string(clue.index) + R"(,"text":")" + word + R"("})";
        ASSERT_EQ(kb_command(command.c_str()), KB_OK) << kb_last_error();
    }

    const char *result = kb_snapshot();
    EXPECT_TRUE(contains(result, "\"state\":\"RoundResult\"")) << result;
    // And now the answers may show.
    EXPECT_TRUE(contains(result, "\"solution\"")) << result;
}

/**
 * A finished forge round must hand the shell the answer it can show: which
 * tray pieces build the target, and the target's own strokes so it is
 * drawn like everything else on the screen — and neither before the round
 * ends, because both ARE the answer.
 */
TEST_F(BridgeTest, ForgeResultCarriesTheCompositionAndTheDrawnTarget)
{
    int status = KB_ERR_REFUSED;
    for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
    {
        status = kb_command(R"({"cmd":"startRound","mode":"KanjiForge"})");
    }
    ASSERT_EQ(status, KB_OK) << kb_last_error();

    const char *playing = kb_snapshot();
    EXPECT_TRUE(contains(playing, "\"tray\"")) << playing;
    EXPECT_FALSE(contains(playing, "\"answerIndices\"")) << playing;
    EXPECT_FALSE(contains(playing, "\"targetStrokes\"")) << playing;

    ASSERT_EQ(kb_command(R"({"cmd":"skipRound"})"), KB_OK) << kb_last_error();
    const char *result = kb_snapshot();
    EXPECT_TRUE(contains(result, "\"state\":\"RoundResult\"")) << result;
    EXPECT_TRUE(contains(result, "\"answerIndices\"")) << result;
    EXPECT_TRUE(contains(result, "\"resultMeanings\"")) << result;
    // Strokes for the target need KanjiVG coverage, which the curated
    // corpus has for the forge pool - their absence would mean the result
    // screen fell back to the system font.
    EXPECT_TRUE(contains(result, "\"targetStrokes\"")) << result;
    // A reveal is Abandoned, not a loss: the banner depends on knowing.
    EXPECT_TRUE(contains(result, "\"outcome\":\"Abandoned\"")) << result;
    kb_command(R"({"cmd":"returnToMenu"})");
}

/**
 * The snapshot must say HOW a round ended, because zero points is what a
 * wrong answer and a reveal have in common. A correct forge, submitted
 * through the same submitOrder command the phone uses, comes back Win.
 */
TEST_F(BridgeTest, AForgedAnswerComesBackAsAWin)
{
    int status = KB_ERR_REFUSED;
    for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
    {
        status = kb_command(R"({"cmd":"startRound","mode":"KanjiForge"})");
    }
    ASSERT_EQ(status, KB_OK) << kb_last_error();
    EXPECT_FALSE(contains(kb_snapshot(), "\"outcome\"")) << "outcome leaked into a live round";

    // The answer read through the engine, played through the C ABI.
    const auto answer = Kotoba::KotobaBattle::get().getKanjiForgeAnswerIndices();
    ASSERT_GE(answer.size(), 2u);
    std::string command = R"({"cmd":"submitOrder","order":[)";
    for (std::size_t i = 0; i < answer.size(); ++i)
    {
        command += (i > 0 ? "," : "") + std::to_string(answer[i]);
    }
    command += "]}";
    ASSERT_EQ(kb_command(command.c_str()), KB_OK) << kb_last_error();

    const char *result = kb_snapshot();
    EXPECT_TRUE(contains(result, "\"state\":\"RoundResult\"")) << result;
    EXPECT_TRUE(contains(result, "\"outcome\":\"Win\"")) << result;
    kb_command(R"({"cmd":"returnToMenu"})");
}

/**
 * A whole Jukugo Dominoes match through the C ABI, the way a shell plays
 * it: try placements, accept the risk events, draw when stuck. Whatever
 * happens, the match must END (no deadlock) and the snapshot must carry
 * the chain — the artifact the design says a match produces (§11, §35).
 */
/// One whole match, played by the least knowledgeable player possible.
/// Declared here so the seeded test below can run it once per deal.
static void playOneJukugoMatchToTheEnd();

TEST_F(BridgeTest, PlaysAJukugoMatchToItsEndThroughTheCApi)
{
    // A named deal, not whatever the clock happened to say. Before this the
    // test failed roughly one run in three and could not be re-run: the deal
    // was seeded from steady_clock and gone by the time anyone looked (#379).
    //
    // Naming the deal is not enough on its own. The dictionary word pool is
    // ALSO shuffled from the clock, and buildGraph keeps the first pool word
    // for each kanji pair, so the board a seeded deal is dealt from was still
    // different every run. Both have to be named, and the pool first: it is
    // what the graph is built from.
    setEnv("KAIWA_GAME_SEED", "20260906");
    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.reloadWordPool()) << "the seeded pool must not be empty";

    // Not three independently seeded deals: the deal seed is read when the
    // rules are built and the generator runs on from there, so these are the
    // first three deals of one seeded generator. That is enough for what was
    // missing - the run is reproducible, so a failure can be re-run.
    static constexpr const char *kSeeds[] = {"1", "7", "20260906"};
    for (const char *seed : kSeeds)
    {
        setEnv("KAIWA_JUKUGO_SEED", seed);
        SCOPED_TRACE(std::string("jukugo seed ") + seed);
        playOneJukugoMatchToTheEnd();
    }

    // Leave the engine as it was found: a seeded pool must not leak into
    // whatever test runs next.
    setEnv("KAIWA_JUKUGO_SEED", "");
    setEnv("KAIWA_GAME_SEED", "");
    game.reloadWordPool();
}

static void playOneJukugoMatchToTheEnd()
{
    int status = KB_ERR_REFUSED;
    for (int attempt = 0; attempt < 8 && status != KB_OK; ++attempt)
    {
        status = kb_command(R"({"cmd":"startRound","mode":"JukugoDominoes"})");
    }
    ASSERT_EQ(status, KB_OK) << kb_last_error();

    const char *opening = kb_snapshot();
    EXPECT_TRUE(contains(opening, "\"table\"")) << opening;
    EXPECT_TRUE(contains(opening, "\"hand\"")) << opening;
    EXPECT_TRUE(contains(opening, "\"confidencePct\"")) << opening;
    EXPECT_FALSE(contains(opening, "\"leftReal\"")) << "the defense answer key must never ship";

    auto &game = Kotoba::KotobaBattle::get();
    // Brute force every placement — the least knowledgeable player
    // possible. The economy may bleed them dry; the MATCH must still end.
    // Measured 2026-09-06: a match ends in 48-208 turns. The old bound of 400
    // was close enough to that spread to be hit by an unlucky run, which is
    // the whole of this test's intermittent failure - not a deadlock, just a
    // budget mistaken for a guarantee. 2000 is far outside the measured range
    // and still catches a match that genuinely cannot end.
    constexpr int kMaxTurns = 2000;
    int turnsTaken = 0;
    for (int turn = 0; turn < kMaxTurns && game.getState() == Kotoba::GameState::Playing; ++turn)
    {
        turnsTaken = turn + 1;
        const auto *match = game.getJukugoMatch();
        ASSERT_NE(match, nullptr);
        if (match->defense.has_value())
        {
            ASSERT_EQ(kb_command(R"({"cmd":"jukugoAccept"})"), KB_OK);
            continue;
        }
        bool played = false;
        for (int i = 0; i < static_cast<int>(match->hand.size()) && !played; ++i)
        {
            for (const char *side : {"Left", "Right"})
            {
                const std::string cmd = std::string(R"({"cmd":"jukugoPlay","index":)") + std::to_string(i) +
                                        R"(,"side":")" + side + R"("})";
                ASSERT_EQ(kb_command(cmd.c_str()), KB_OK);
                const auto *now = game.getJukugoMatch();
                if (now == nullptr || now->defense.has_value() || game.getState() != Kotoba::GameState::Playing)
                {
                    played = true; // something advanced; reassess from the top
                    break;
                }
                if (!now->chain.empty() && now->chain.back().byPlayer && now->hand.size() < match->hand.size())
                {
                    played = true;
                    break;
                }
            }
        }
        if (!played && game.getState() == Kotoba::GameState::Playing && !game.getJukugoMatch()->defense.has_value())
        {
            ASSERT_EQ(kb_command(R"({"cmd":"jukugoDraw"})"), KB_OK);
        }
    }

    // Say WHY it did not end, and how long it took even when it did. Both
    // seeds are named above, so this line is reproducible: 140, 102 and 176
    // turns, measured 2026-09-06. A run that prints different numbers means
    // something upstream of the deal changed, which is worth knowing (#379).
    std::printf("[jukugo] match ended after %d turn(s)\n", turnsTaken);
    const auto *finalMatch = game.getJukugoMatch();
    EXPECT_EQ(game.getState(), Kotoba::GameState::RoundResult)
        << "a match must always end. turns=" << turnsTaken << " (limit " << kMaxTurns << ")"
        << ", hand=" << (finalMatch != nullptr ? finalMatch->hand.size() : 0)
        << ", chain=" << (finalMatch != nullptr ? finalMatch->chain.size() : 0)
        << ", defensePending=" << (finalMatch != nullptr && finalMatch->defense.has_value());
    const char *result = kb_snapshot();
    EXPECT_TRUE(contains(result, "\"chain\"")) << result;
    EXPECT_TRUE(contains(result, "\"outcome\"")) << result;
    kb_command(R"({"cmd":"returnToMenu"})");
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
