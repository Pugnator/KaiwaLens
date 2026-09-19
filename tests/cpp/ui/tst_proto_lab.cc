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

TEST_F(ProtoLab, ScopaKeepsEverySeatInTheGame)
{
    // A human found this in one game and 300 bot games had missed it: with
    // "refill only on trail", capturing spent a card with no replacement while
    // trailing topped the hand back up, so the seat that captured ran out and
    // was skipped while the other played on. Capturing removed you from the
    // game. Hand sizes must stay within one card of each other.
    auto m = makeMatch(Game::Scopa, world, 11, 2, -1);
    ASSERT_TRUE(m);
    int guard = 0;
    while (!m->over() && guard++ < 500)
    {
        const int seat = m->seatToAct();
        const std::string cmd = m->botCommand(seat);
        ASSERT_FALSE(cmd.empty());
        std::string out;
        ASSERT_TRUE(m->command(cmd, out)) << out;

        // render() prints "hand:" for every seat in a bot-only match.
        const std::string view = m->render();
        std::vector<std::size_t> sizes;
        for (std::size_t pos = view.find("hand:"); pos != std::string::npos; pos = view.find("hand:", pos + 1))
        {
            const std::size_t eol = view.find('\n', pos);
            const std::string tail = view.substr(pos + 5, eol - pos - 5);
            // Count kanji by counting the spaces that separate them.
            sizes.push_back(static_cast<std::size_t>(std::count(tail.begin(), tail.end(), ' ')));
        }
        ASSERT_EQ(sizes.size(), 2u) << view;
        const auto lo = *std::min_element(sizes.begin(), sizes.end());
        const auto hi = *std::max_element(sizes.begin(), sizes.end());
        EXPECT_LE(hi - lo, 1u) << "hands drifted apart:\n" << view;
    }
}

TEST_F(ProtoLab, ScopaTakesTheWordAndHonoursItsDirection)
{
    // The first thing a player typed was the WORD - "play 山家" - and the
    // engine answered "you do not hold 山家". Naming the compound is also the
    // stronger claim, so the order named is the order scored.
    //
    // The direction check had a bug worth a regression test: the claim was
    // rebuilt from the halves AFTER they were swapped into (my card, layout
    // card) order, which reversed it whenever the player's own kanji was the
    // second one, and scored a correct 海流 as the non-word 流海.
    auto m = makeMatch(Game::Scopa, world, 4, 2, 0);
    ASSERT_TRUE(m);

    // Find a capture that exists in this deal, then name it both ways.
    std::string err;
    std::string mine, table, word;
    for (const auto &k : world.kanji)
    {
        for (const auto &j : world.kanji)
        {
            if (k != j && world.word(k, j) != nullptr)
            {
                // Only the rendered hand/layout can be played, so probe the
                // engine rather than guessing at the deal.
                std::string out;
                auto probe = makeMatch(Game::Scopa, world, 4, 2, 0);
                if (probe->command("play " + k + j, out) && out.rfind("captured", 0) == 0)
                {
                    mine = k;
                    table = j;
                    word = k + j;
                    break;
                }
            }
        }
        if (!word.empty())
        {
            break;
        }
    }
    ASSERT_FALSE(word.empty()) << "no capture available in this deal to test with";

    std::string out;
    auto right = makeMatch(Game::Scopa, world, 4, 2, 0);
    EXPECT_TRUE(right->command("play " + word, out));
    EXPECT_EQ(out.rfind("captured", 0), 0u) << out;

    // The reverse is a different claim, and a wrong one.
    const auto parts = splitCompound(word);
    const std::string reversed = parts.second + parts.first;
    if (world.word(parts.second, parts.first) == nullptr)
    {
        auto wrong = makeMatch(Game::Scopa, world, 4, 2, 0);
        std::string out2;
        EXPECT_TRUE(wrong->command("play " + reversed, out2));
        EXPECT_EQ(out2.find("captured"), std::string::npos) << out2;
        EXPECT_NE(out2.find("is not a word"), std::string::npos) << out2;
    }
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
