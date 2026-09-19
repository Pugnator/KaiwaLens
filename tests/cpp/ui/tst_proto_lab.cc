/**
 * @file tst_proto_lab.cc
 * @brief The prototype lab still runs: every game finishes, nothing stalls.
 *
 * These are experiments, so they are not tested for balance or fun — only that
 * each engine completes a match under bot play without stalling or looping.
 * Every defect this file guards against was found by self-play rather than
 * imagined: an eight-turn Scopa, a 3,904-turn Go Fish, and a Blind Kanji that
 * could reach a seat with no legal action (GAME_RESEARCH/PAPER_PLAYTEST.md
 * §Engine self-play).
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hpp"
#include "nihongo/proto_lab.hpp"

#include <dict_search.hpp>

namespace
{

using namespace Kotoba::Proto;

class ProtoLab : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
        search = std::make_unique<Search::DictSearch>();
        std::string err;
        // The same knobs the CLI defaults to, so a failure here is a failure a
        // player would have met.
        ASSERT_TRUE(buildWorld(*search, 48, 800, 11, world, err, 8)) << err;
        ASSERT_GE(world.kanji.size(), 20u);
        ASSERT_GE(world.graph.words.size(), 50u);
    }

    std::unique_ptr<Search::DictSearch> search;
    World world;
};

} // namespace

TEST_F(ProtoLab, EveryPrototypeFinishesWithoutStalling)
{
    for (const Game g : {Game::Scopa, Game::GoFish, Game::Trick, Game::Claim, Game::Blind})
    {
        const int seats = (g == Game::GoFish || g == Game::Claim) ? 4 : 2;
        const auto st = selfPlay(g, world, seats, 11, 20);
        EXPECT_EQ(st.games, 20) << gameName(g);
        EXPECT_EQ(st.stalls, 0) << gameName(g) << ": " << st.note;
        // A match that never ends and a match that ends instantly are both
        // broken; the bounds are wide enough to be about breakage, not tuning.
        EXPECT_GT(st.meanTurns, 3.0) << gameName(g) << " ends too fast";
        EXPECT_LT(st.meanTurns, 500.0) << gameName(g) << " runs away";
    }
}

TEST_F(ProtoLab, ASeedReproducesTheDeal)
{
    // Every finding in PAPER_PLAYTEST.md is quoted with its seed; that is only
    // worth anything if the seed determines the game.
    auto a = makeMatch(Game::Scopa, world, 4242, 2, -1);
    auto b = makeMatch(Game::Scopa, world, 4242, 2, -1);
    ASSERT_TRUE(a && b);
    EXPECT_EQ(a->render(), b->render());

    auto c = makeMatch(Game::Scopa, world, 99, 2, -1);
    ASSERT_TRUE(c);
    EXPECT_NE(a->render(), c->render());
}

TEST_F(ProtoLab, TheViewNeverListsLegalMoves)
{
    // LEARNING_GAME_ORACLE.md L6. If the interface shows which cards are
    // playable, the machine performed the retrieval and the player learned
    // nothing. legalCount() is for bots; it must not leak into render().
    auto m = makeMatch(Game::Scopa, world, 7, 2, 0);
    ASSERT_TRUE(m);
    const std::string view = m->render();
    EXPECT_EQ(view.find("legal"), std::string::npos);
    EXPECT_EQ(view.find("playable"), std::string::npos);
    EXPECT_EQ(view.find("you can play"), std::string::npos);
}

TEST_F(ProtoLab, AWrongWordIsRefusedWithTheTruth)
{
    // The cognitive-conflict branch (L4): a refusal that teaches nothing spends
    // the learner's attention for nothing.
    auto m = makeMatch(Game::GoFish, world, 3, 3, 0);
    ASSERT_TRUE(m);
    std::string out;
    // Not a two-kanji word at all: the engine must say so rather than shrug.
    EXPECT_FALSE(m->command("ask 1 x", out));
    EXPECT_FALSE(out.empty());
}
