/**
 * @file tst_game_corpus.cc
 * @brief The trimmed corpus still plays every game (#360 / #370 phase 0).
 *
 * The diet is only defensible if nothing the games need went with it, and
 * that cannot be argued from table names — it has to be played. Point
 * KAIWA_GAME_CORPUS at a file built by
 *
 *     kaiwa_cli --make-game-corpus <path>
 *
 * and this starts a real round of every mode against it. Without the
 * variable the test skips: building the corpus takes a minute and needs a
 * fully populated source, which CI machines do not have.
 */

#include <nihongo/kotoba_battle.hpp>
#include <dict_search.hpp>
#include <kaiwa_runtime.hpp>
#include <settings/manager.hpp>
#include <dicts/game_corpus.hpp>

#include <SQLiteCpp/SQLiteCpp.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <string>

namespace
{
std::string gameCorpusPath()
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    const char *value = std::getenv("KAIWA_GAME_CORPUS");
    return value != nullptr ? std::string(value) : std::string();
}
} // namespace

/// Skips the test unless @p path names a game corpus.
#define SKIP_WITHOUT_GAME_CORPUS(path)                                                                                 \
    if ((path).empty() || !std::filesystem::exists(path))                                                              \
    {                                                                                                                  \
        GTEST_SKIP() << "Set KAIWA_GAME_CORPUS to a corpus built with "                                                \
                        "`kaiwa_cli --make-game-corpus <path>` to run this.";                                          \
    }

TEST(GameCorpus, KeepsWhatTheGamesReadAndDropsTheRest)
{
    const std::string path = gameCorpusPath();
    SKIP_WITHOUT_GAME_CORPUS(path);
    Settings::setDatabasePathOverrides(path, "");

    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));
    game.setWordSource(Kotoba::WordSource::Dictionary);
    game.setJlptFilter("N5");
    ASSERT_TRUE(game.reloadWordPool());
    EXPECT_GT(game.getWordPoolSize(), 0);

    Settings::setDatabasePathOverrides("", "");
}

/**
 * Spec 021 US4: the trimmed corpus carries WordNet's synonyms. They are the
 * exclusion set's third input and the "Same family" line's only source, so a
 * game corpus without them silently downgrades both. 11,753 rows - a
 * rounding error next to Tatoeba.
 *
 * A source corpus built before WORDNET_SYN was enabled has no such table and
 * the cut skips it; this test says so rather than failing, because what it
 * guards is the CUT, not the player's download history.
 */
TEST(GameCorpus, CarriesSynonyms)
{
    const std::string path = gameCorpusPath();
    SKIP_WITHOUT_GAME_CORPUS(path);
    SQLite::Database db(path, SQLite::OPEN_READONLY);
    if (!db.tableExists("WordNetSynonyms"))
    {
        GTEST_SKIP() << "this corpus was cut from a source without WORDNET_SYN installed";
    }
    SQLite::Statement count(db, "SELECT COUNT(*) FROM WordNetSynonyms;");
    ASSERT_TRUE(count.executeStep());
    EXPECT_GT(count.getColumn(0).getInt64(), 0) << "the table was carried but left empty";
}

TEST(GameCorpus, EveryModeStartsARound)
{
    const std::string path = gameCorpusPath();
    SKIP_WITHOUT_GAME_CORPUS(path);
    Settings::setDatabasePathOverrides(path, "");

    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));
    game.setWordSource(Kotoba::WordSource::Dictionary);
    game.setJlptFilter("N5");

    // Every mode the standalone game offers. KanjiReveal is retired from
    // the menu (#352) and Daily is Classic with a multiplier, so both are
    // covered by what is here.
    using Kotoba::GameMode;
    const struct
    {
        GameMode mode;
        const char *name;
    } modes[] = {
        {GameMode::Classic, "Classic"},
        {GameMode::MeaningClue, "MeaningClue"},
        {GameMode::Crossword, "Crossword"},
        {GameMode::KanjiDuel, "KanjiDuel"},
        {GameMode::KanjiForge, "KanjiForge"},
        {GameMode::SentenceBuilder, "SentenceBuilder"},
        {GameMode::PatternHunt, "PatternHunt"},
        {GameMode::Gairaigo, "Gairaigo"},
        {GameMode::Cloze, "Cloze"},
        {GameMode::JukugoDominoes, "JukugoDominoes"},
        {GameMode::KanjiSolitaire, "KanjiSolitaire"},
        {GameMode::ChainPuzzle, "ChainPuzzle"},
        {GameMode::HomophoneDuel, "HomophoneDuel"},
        {GameMode::Antonym, "Antonym"},
    };

    // Retries are part of the contract, not leniency: the sentence-sampling
    // modes scan 200 random sentences and give up with "Try again" when none
    // clears the level filter — the full corpus behaves the same way, so a
    // single attempt would test the sampler's luck rather than the corpus.
    constexpr int kAttempts = 8;
    for (const auto &m : modes)
    {
        bool started = false;
        for (int attempt = 0; attempt < kAttempts && !started; ++attempt)
        {
            started = game.startRound(m.mode);
        }
        EXPECT_TRUE(started) << m.name << " failed " << kAttempts << " times: " << game.getLastError();
        game.skipRound();
        game.returnToMenu();
    }

    Settings::setDatabasePathOverrides("", "");
}

/**
 * Cut's answer key against REAL data (D17b): the fixtures cannot catch a
 * query that is wrong about the actual tables. 学 is the canary — its
 * radical is 子 (general), strokes 6–8 — and it must answer on BOTH
 * corpus shapes: the game corpus reads the shipped KanjiVG_stroke_group
 * table, a full corpus falls back to parsing its raw SVG.
 */
TEST(GameCorpus, CutAnswersExistForOrdinaryKanji)
{
    const std::string path = gameCorpusPath();
    SKIP_WITHOUT_GAME_CORPUS(path);
    Settings::setDatabasePathOverrides(path, "");

    auto &search = Search::DictSearch::sharedInstance();
    ASSERT_TRUE(search && search->graph);
    const auto answers = search->graph->radical_stroke_answers_for_code_point(0x5B66); // 学
    ASSERT_FALSE(answers.empty()) << "the Cut quiz has no answer for 学 - the query is broken";
    EXPECT_EQ(answers.front().element, "子") << "子, the classical radical, ranks first";
    EXPECT_EQ(answers.front().strokes, (std::vector<int>{5, 6, 7}));

    // 去 carries two marks (土 nelson, 厶 tradit): both must stand as
    // separate answers, traditional first (the unioned-key lesson).
    const auto dual = search->graph->radical_stroke_answers_for_code_point(0x53BB);
    ASSERT_EQ(dual.size(), 2u);
    EXPECT_EQ(dual.front().kind, "tradit");

    // 四's 囗 is an ENCLOSURE: KanjiVG stores it as two fragments (part
    // 1 = strokes 1–2, part 2 = the closing 5). One radical, one answer
    // — a field log showed the complete square failed against its own
    // halves (T 四>囗 missed picked:1,2,5 key:[囗=1,2 | 囗=5]).
    const auto enclosure = search->graph->radical_stroke_answers_for_code_point(0x56DB);
    ASSERT_EQ(enclosure.size(), 1u) << "fragments of one component are one answer";
    EXPECT_EQ(enclosure.front().element, "囗");
    EXPECT_EQ(enclosure.front().strokes, (std::vector<int>{0, 1, 4}));

    Settings::setDatabasePathOverrides("", "");
}
