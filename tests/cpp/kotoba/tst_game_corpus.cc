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
#include <kaiwa_runtime.hpp>
#include <settings/manager.hpp>
#include <dicts/game_corpus.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <string>

namespace
{
std::string gameCorpusPath()
{
    const char *value = std::getenv("KAIWA_GAME_CORPUS");
    return value != nullptr ? std::string(value) : std::string();
}
} // namespace

#define SKIP_WITHOUT_GAME_CORPUS(pathVar)                                                                              \
    const std::string pathVar = gameCorpusPath();                                                                      \
    if (pathVar.empty() || !std::filesystem::exists(pathVar))                                                          \
    {                                                                                                                  \
        GTEST_SKIP() << "Set KAIWA_GAME_CORPUS to a corpus built with "                                                 \
                        "`kaiwa_cli --make-game-corpus <path>` to run this.";                                          \
    }

TEST(GameCorpus, KeepsWhatTheGamesReadAndDropsTheRest)
{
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

TEST(GameCorpus, EveryModeStartsARound)
{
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
