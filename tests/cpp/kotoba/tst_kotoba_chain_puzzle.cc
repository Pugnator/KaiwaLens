/**
 * The Chain Puzzle (D24). What these pin down is what makes a puzzle a
 * puzzle rather than a sandbox: it is ALWAYS solvable (generated from a
 * solution), the whole problem is visible, retreat is possible, a
 * mistake is charged once, and decoys never open a second answer.
 */
#include <gtest/gtest.h>

#include "nihongo/kotoba_chain_puzzle.hpp"

#include <set>
#include <string>

using namespace Kotoba;
using ChainPuzzle::Puzzle;
using ChainPuzzle::Rules;

namespace
{
std::vector<Jukugo::PoolWord> pool()
{
    return {
        {"大学", "だいがく", "university", "N5"}, {"学生", "がくせい", "student", "N5"},
        {"学校", "がっこう", "school", "N5"},     {"生活", "せいかつ", "life", "N4"},
        {"活動", "かつどう", "activity", "N3"},   {"動物", "どうぶつ", "animal", "N5"},
        {"校長", "こうちょう", "principal", "N2"}, {"人生", "じんせい", "one's life", "N4"},
        {"大人", "おとな", "adult", "N5"},        {"人物", "じんぶつ", "person", "N3"},
        {"物語", "ものがたり", "tale", "N3"},     {"言語", "げんご", "language", "N2"},
        {"学問", "がくもん", "scholarship", "N2"}, {"質問", "しつもん", "question", "N5"},
        {"電車", "でんしゃ", "train", "N5"},      {"電気", "でんき", "electricity", "N5"},
        {"気分", "きぶん", "mood", "N4"},         {"分野", "ぶんや", "field", "N2"},
        {"野生", "やせい", "wild", "N3"},         {"車内", "しゃない", "inside", "N3"},
        {"内容", "ないよう", "content", "N2"},
    };
}

Rules makeRules(uint32_t seed = 7) { return Rules(Jukugo::buildGraph(pool()), seed); }

/// Play the puzzle to the end WITH LOOKAHEAD: try a tile, and retreat
/// when the rest cannot be finished. This is how a solver must work —
/// greedy alone is not enough, which is the point (see the test below).
bool solveWithBacktracking(Rules &rules, Puzzle &p, std::set<std::string> &discovered,
                           int depth = 0)
{
    if (p.solved)
    {
        return true;
    }
    if (depth > 32)
    {
        return false;
    }
    for (int i = 0; i < static_cast<int>(p.tray.size()); ++i)
    {
        if (p.tray[static_cast<std::size_t>(i)].placed)
        {
            continue;
        }
        if (!rules.place(p, i, discovered).placed)
        {
            continue;
        }
        if (solveWithBacktracking(rules, p, discovered, depth + 1))
        {
            return true;
        }
        rules.undo(p);
    }
    return false;
}

/// Always take the first legal tile, never retreat.
bool solveGreedily(Rules &rules, Puzzle &p, std::set<std::string> &discovered)
{
    for (int guard = 0; guard < 64 && !p.solved; ++guard)
    {
        const int tile = rules.hint(p);
        if (tile < 0 || !rules.place(p, tile, discovered).placed)
        {
            return false;
        }
    }
    return p.solved;
}
} // namespace

TEST(ChainPuzzleGenerate, EveryPuzzleIsSolvableByConstruction)
{
    // The one guarantee that matters: it was walked before it was dealt.
    for (uint32_t seed = 1; seed <= 30; ++seed)
    {
        Rules rules = makeRules(seed);
        Puzzle p;
        ASSERT_TRUE(rules.generate(p, 4, 0, 0)) << "seed " << seed;
        EXPECT_EQ(p.tray.size(), 4u);
        EXPECT_EQ(p.required, 4);
        EXPECT_EQ(p.end, p.start);
        EXPECT_FALSE(p.solved);
        // Solvability is a CONSTRUCTION guarantee, so it must hold under
        // a real solver (with retreat), not merely under a lucky greedy
        // run — see ARequiresLookahead below for why that distinction is
        // the whole design.
        EXPECT_GE(rules.solutionCount(p), 1) << "seed " << seed << " has no solution at all";
        std::set<std::string> discovered;
        EXPECT_TRUE(solveWithBacktracking(rules, p, discovered))
            << "seed " << seed << " is unsolvable";
        EXPECT_EQ(p.chain.size(), 4u);
    }
}

TEST(ChainPuzzleGenerate, TheWholeProblemIsVisibleAndNoKanjiRepeats)
{
    Rules rules = makeRules(3);
    Puzzle p;
    ASSERT_TRUE(rules.generate(p, 5, 0, 0));
    // Face-up from move one: nothing is hidden, nothing is drawn.
    std::set<std::string> seen{p.start};
    for (const auto &tile : p.tray)
    {
        EXPECT_FALSE(tile.placed);
        EXPECT_TRUE(seen.insert(tile.kanji).second) << "a kanji appears twice: " << tile.kanji;
    }
}

TEST(ChainPuzzlePlace, ALegalTileExtendsTheChainAndTeachesItsWord)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Puzzle p;
    p.start = "\xE5\xAD\xA6"; // 学
    p.end = p.start;
    p.tray = {{"\xE7\x94\x9F", false, false}, {"\xE8\xBB\x8A", false, false}}; // 生, 車
    p.required = 2;

    const auto wrong = rules.place(p, 1, discovered); // 学車 is not a word
    EXPECT_FALSE(wrong.placed);
    EXPECT_EQ(p.mistakes, 1);
    EXPECT_EQ(p.moves, 1);
    EXPECT_TRUE(p.tried("\xE5\xAD\xA6", "\xE8\xBB\x8A"));

    // Charged once: the same wrong pair again is a no-op (D5).
    const auto again = rules.place(p, 1, discovered);
    EXPECT_TRUE(again.repeated);
    EXPECT_EQ(p.mistakes, 1) << "an answered question is never charged twice";
    EXPECT_EQ(p.moves, 1);

    const auto ok = rules.place(p, 0, discovered); // 学生
    ASSERT_TRUE(ok.placed);
    EXPECT_EQ(ok.link.surface, "\xE5\xAD\xA6\xE7\x94\x9F");
    EXPECT_EQ(ok.link.reading, "がくせい");
    EXPECT_TRUE(ok.link.discovered) << "the reveal is the payoff, per link";
    EXPECT_EQ(p.end, "\xE7\x94\x9F") << "the placed tile becomes the new end";
    EXPECT_TRUE(p.tray[0].placed);
}

TEST(ChainPuzzleUndo, RetreatIsAlwaysPossibleButNeverFree)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Puzzle p;
    p.start = "\xE5\xAD\xA6";
    p.end = p.start;
    p.tray = {{"\xE7\x94\x9F", false, false}, {"\xE6\xB4\xBB", false, false}}; // 生, 活
    p.required = 2;

    ASSERT_TRUE(rules.place(p, 0, discovered).placed); // 学生
    ASSERT_TRUE(rules.place(p, 1, discovered).placed); // 生活
    EXPECT_TRUE(p.solved);
    const int movesAtSolve = p.moves;

    ASSERT_TRUE(rules.undo(p));
    EXPECT_FALSE(p.solved);
    EXPECT_EQ(p.chain.size(), 1u);
    EXPECT_EQ(p.end, "\xE7\x94\x9F") << "the end walks back one link";
    EXPECT_FALSE(p.tray[1].placed);
    EXPECT_EQ(p.moves, movesAtSolve) << "undo does not refund the move - par must mean something";

    ASSERT_TRUE(rules.undo(p));
    EXPECT_EQ(p.end, p.start) << "back to the anchor";
    EXPECT_TRUE(p.chain.empty());
    EXPECT_FALSE(rules.undo(p)) << "nothing left to retract";
}

TEST(ChainPuzzleDecoys, ADecoyBelongsToNoSolutionAndDoesNotBlockOne)
{
    for (uint32_t seed = 1; seed <= 20; ++seed)
    {
        Rules rules = makeRules(seed);
        Puzzle p;
        ASSERT_TRUE(rules.generate(p, 4, 2, 0)) << "seed " << seed;
        EXPECT_EQ(p.required, 4) << "decoys do not raise the bar";
        int decoys = 0;
        for (const auto &tile : p.tray)
        {
            decoys += tile.decoy ? 1 : 0;
        }
        EXPECT_LE(decoys, 2);
        // Solvable with the decoys sitting there, untouched.
        std::set<std::string> discovered;
        EXPECT_TRUE(solveWithBacktracking(rules, p, discovered)) << "seed " << seed;
        for (const auto &tile : p.tray)
        {
            if (tile.decoy)
            {
                EXPECT_FALSE(tile.placed) << "a decoy was placed - it was not a decoy";
            }
        }
    }
}

TEST(ChainPuzzleSolutions, TheGeneratorReportsHowForcedThePathIs)
{
    Rules rules = makeRules(11);
    Puzzle p;
    ASSERT_TRUE(rules.generate(p, 4, 0, 0));
    // At least one ordering solves it — that is the construction
    // guarantee, stated as a number the difficulty ramp can read.
    EXPECT_GE(rules.solutionCount(p), 1);

    // Solve it, and the remaining count collapses to the empty path.
    std::set<std::string> discovered;
    ASSERT_TRUE(solveWithBacktracking(rules, p, discovered));
    EXPECT_EQ(rules.solutionCount(p), 1) << "nothing left to place is one (empty) solution";
}

/**
 * The property that makes this a puzzle rather than a to-do list:
 * taking the first legal tile every time is NOT always enough. Some
 * puzzles require looking ahead and retreating — which is exactly why
 * undo exists, and why the solitaire's "any legal move" loop was not a
 * game (D24). Measured over seeds, not asserted per seed: the ratio is
 * the difficulty dial.
 */
TEST(ChainPuzzleGenerate, SomePuzzlesRequireLookaheadAndThatIsThePoint)
{
    int greedyWon = 0;
    int total = 0;
    for (uint32_t seed = 1; seed <= 40; ++seed)
    {
        Rules rules = makeRules(seed);
        Puzzle p;
        if (!rules.generate(p, 4, 0, 0))
        {
            continue;
        }
        ++total;
        std::set<std::string> discovered;
        greedyWon += solveGreedily(rules, p, discovered) ? 1 : 0;

        // Whatever greedy did, a real solver always finishes it.
        Rules rules2 = makeRules(seed);
        Puzzle p2;
        ASSERT_TRUE(rules2.generate(p2, 4, 0, 0));
        std::set<std::string> discovered2;
        EXPECT_TRUE(solveWithBacktracking(rules2, p2, discovered2)) << "seed " << seed;
    }
    ASSERT_GT(total, 0);
    EXPECT_LT(greedyWon, total) << "if greedy always wins, there is nothing to solve";
}

TEST(ChainPuzzleReset, StartingOverKeepsTheRecordOfWhatItCost)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Puzzle p;
    p.start = "\xE5\xAD\xA6";
    p.end = p.start;
    p.tray = {{"\xE7\x94\x9F", false, false}, {"\xE8\xBB\x8A", false, false}};
    p.required = 2;
    rules.place(p, 1, discovered); // wrong
    rules.place(p, 0, discovered); // 学生
    const int moves = p.moves;
    const int mistakes = p.mistakes;

    rules.reset(p);
    EXPECT_TRUE(p.chain.empty());
    EXPECT_EQ(p.end, p.start);
    EXPECT_FALSE(p.tray[0].placed);
    EXPECT_EQ(p.moves, moves) << "the cost is remembered";
    EXPECT_EQ(p.mistakes, mistakes);
    EXPECT_TRUE(p.tried("\xE5\xAD\xA6", "\xE8\xBB\x8A")) << "and so is the answered question";
}
