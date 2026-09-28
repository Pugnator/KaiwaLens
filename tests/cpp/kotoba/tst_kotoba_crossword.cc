/**
 * @file tst_kotoba_crossword.cc
 * @brief Crossword grid generation (issue #298).
 *
 * The Mini Crossword mode is enabled in the UI and generateGrid had no tests
 * at all — which for a backtracking generator over a randomised candidate list
 * is where the edge cases live: no valid intersections, words longer than the
 * grid, an empty pool, a caller that forgot to populate a field.
 *
 * These assert the *contract* rather than a particular puzzle: a returned grid
 * is always well-formed and self-consistent, every placement is inside the
 * grid and matches the cells it claims, and a failure is an empty placement
 * list rather than a crash, a hang, or a half-built grid.
 */

#include <gtest/gtest.h>

#include "nihongo/kotoba_crossword.hpp"

#include <string>
#include <vector>

namespace
{
using Kotoba::CrosswordGrid;
using Kotoba::Direction;
using Kotoba::GameWord;

/// Fixed seed so a randomised generator produces the same puzzle every run.
/// Without this the suite would be flaky by construction.
constexpr unsigned kSeed = 20260810u;

GameWord makeWord(std::string reading, std::string meaning, int charCount)
{
    GameWord w;
    w.reading = std::move(reading);
    w.surface = w.reading;
    w.meaning = std::move(meaning);
    w.charCount = charCount;
    return w;
}

/// Words sharing kana so intersections are actually possible.
std::vector<GameWord> intersectingPool()
{
    return {
        makeWord("かめら", "camera", 3),     makeWord("かたな", "sword", 3),  makeWord("たなか", "Tanaka", 3),
        makeWord("なかま", "companion", 3),  makeWord("まくら", "pillow", 3), makeWord("くらす", "to live", 3),
        makeWord("すいか", "watermelon", 3), makeWord("いかり", "anchor", 3), makeWord("りかい", "understanding", 3),
        makeWord("かいだん", "stairs", 4),
    };
}

/// Split a UTF-8 string into codepoint-ish characters, mirroring the
/// generator's own splitting so placements can be checked against cells.
std::vector<std::string> splitChars(const std::string &s)
{
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();)
    {
        const auto c = static_cast<unsigned char>(s[i]);
        size_t len = 1;
        if (c >= 0xF0)
        {
            len = 4;
        }
        else if (c >= 0xE0)
        {
            len = 3;
        }
        else if (c >= 0xC0)
        {
            len = 2;
        }
        if (i + len > s.size())
        {
            break;
        }
        out.push_back(s.substr(i, len));
        i += len;
    }
    return out;
}

/// Every invariant a returned grid must satisfy, whatever the input.
void expectWellFormed(const CrosswordGrid &grid, int width, int height)
{
    EXPECT_EQ(grid.width, width);
    EXPECT_EQ(grid.height, height);

    ASSERT_EQ(static_cast<int>(grid.cells.size()), height) << "cells must always be allocated, even on failure";
    ASSERT_EQ(static_cast<int>(grid.userInput.size()), height) << "userInput must match cells; the UI indexes both";
    for (std::size_t r = 0; r < grid.cells.size(); ++r)
    {
        EXPECT_EQ(static_cast<int>(grid.cells[r].size()), width);
        EXPECT_EQ(static_cast<int>(grid.userInput[r].size()), width);
    }

    for (const auto &p : grid.placements)
    {
        const auto kana = splitChars(p.word.reading);
        ASSERT_FALSE(kana.empty());

        const int endRow = p.dir == Direction::Vertical ? p.row + static_cast<int>(kana.size()) - 1 : p.row;
        const int endCol = p.dir == Direction::Horizontal ? p.col + static_cast<int>(kana.size()) - 1 : p.col;

        EXPECT_GE(p.row, 0);
        EXPECT_GE(p.col, 0);
        EXPECT_LT(endRow, height) << "placement runs off the bottom: " << p.word.reading;
        EXPECT_LT(endCol, width) << "placement runs off the right: " << p.word.reading;

        // The grid must actually contain the word it claims to have placed.
        for (size_t i = 0; i < kana.size(); ++i)
        {
            const int r = p.dir == Direction::Vertical ? p.row + static_cast<int>(i) : p.row;
            const int c = p.dir == Direction::Horizontal ? p.col + static_cast<int>(i) : p.col;
            ASSERT_GE(r, 0);
            ASSERT_GE(c, 0);
            ASSERT_LT(r, height);
            ASSERT_LT(c, width);
            EXPECT_EQ(Kotoba::cellAt(grid.cells, r, c), kana[i])
                << "cell (" << r << "," << c << ") disagrees with placement of " << p.word.reading;
        }
    }
}

TEST(KotobaCrossword, GeneratesAPuzzleFromAnIntersectingPool)
{
    const auto grid = Kotoba::generateGrid(intersectingPool(), 6, 6, 6, 1000, kSeed);
    expectWellFormed(grid, 6, 6);
    EXPECT_GE(grid.placements.size(), 2u) << "an intersecting pool should place more than the seed word";
}

TEST(KotobaCrossword, SameSeedGivesTheSamePuzzle)
{
    // Determinism is the precondition for a daily puzzle that is the same for
    // everyone, and for this suite not being flaky.
    const auto pool = intersectingPool();
    const auto a = Kotoba::generateGrid(pool, 6, 6, 6, 1000, kSeed);
    const auto b = Kotoba::generateGrid(pool, 6, 6, 6, 1000, kSeed);

    ASSERT_EQ(a.placements.size(), b.placements.size());
    for (size_t i = 0; i < a.placements.size(); ++i)
    {
        EXPECT_EQ(a.placements[i].word.reading, b.placements[i].word.reading);
        EXPECT_EQ(a.placements[i].row, b.placements[i].row);
        EXPECT_EQ(a.placements[i].col, b.placements[i].col);
        EXPECT_EQ(a.placements[i].dir, b.placements[i].dir);
    }
    EXPECT_EQ(a.cells, b.cells);
}

TEST(KotobaCrossword, DifferentSeedsAreAllowedToDiffer)
{
    // Not asserting they DO differ — that would be a coin flip — only that a
    // different seed still yields a valid grid rather than tripping over an
    // assumption baked in from the default seeding.
    const auto grid = Kotoba::generateGrid(intersectingPool(), 6, 6, 6, 1000, kSeed + 1);
    expectWellFormed(grid, 6, 6);
}

TEST(KotobaCrossword, TooFewWordsFailsCleanly)
{
    const std::vector<GameWord> pool = {makeWord("かめら", "camera", 3), makeWord("かたな", "sword", 3)};
    const auto grid = Kotoba::generateGrid(pool, 6, 6, 6, 1000, kSeed);

    EXPECT_TRUE(grid.placements.empty());
    // Still a usable, correctly sized object — the UI indexes cells before it
    // looks at placements.
    expectWellFormed(grid, 6, 6);
}

TEST(KotobaCrossword, EmptyPoolFailsCleanly)
{
    const auto grid = Kotoba::generateGrid({}, 5, 5, 6, 1000, kSeed);
    EXPECT_TRUE(grid.placements.empty());
    expectWellFormed(grid, 5, 5);
}

TEST(KotobaCrossword, WordsLongerThanTheGridAreRejectedNotTruncated)
{
    // Every word is 6 kana in a 4×4 grid: nothing can fit, and the generator
    // must say so rather than place a word that runs off the edge.
    std::vector<GameWord> pool;
    for (const auto *reading : {"あいうえおか", "かきくけこさ", "さしすせそた", "たちつてとな", "なにぬねのは"})
    {
        pool.push_back(makeWord(reading, "meaning", 6));
    }

    const auto grid = Kotoba::generateGrid(pool, 4, 4, 6, 1000, kSeed);
    EXPECT_TRUE(grid.placements.empty());
    expectWellFormed(grid, 4, 4);
}

TEST(KotobaCrossword, NoSharedCharactersStillProducesAValidGrid)
{
    // Disjoint kana: no intersection is possible, so only the seed word can be
    // placed. The generator must stop, not spin through its whole iteration
    // budget building something invalid.
    const std::vector<GameWord> pool = {
        makeWord("あいう", "a", 3), makeWord("かきく", "b", 3), makeWord("さしす", "c", 3),
        makeWord("たちつ", "d", 3), makeWord("なにぬ", "e", 3),
    };

    const auto grid = Kotoba::generateGrid(pool, 6, 6, 6, 1000, kSeed);
    expectWellFormed(grid, 6, 6);
    EXPECT_LE(grid.placements.size(), 1u) << "disjoint words cannot intersect, so only the seed word can be placed";
}

TEST(KotobaCrossword, WordsWithoutCharCountAreMeasuredNotDiscarded)
{
    // charCount is caller-populated and defaults to 0. It used to be trusted
    // outright, so a caller that forgot it had every word filtered out and got
    // an empty grid with nothing explaining why.
    auto pool = intersectingPool();
    for (auto &w : pool)
    {
        w.charCount = 0;
    }

    const auto grid = Kotoba::generateGrid(pool, 6, 6, 6, 1000, kSeed);
    expectWellFormed(grid, 6, 6);
    EXPECT_FALSE(grid.placements.empty()) << "unset charCount must be measured from the reading, not treated as zero";
}

TEST(KotobaCrossword, DegenerateGridSizesDoNotCrash)
{
    // Sizes outside the documented 4–6 range reach this function from settings
    // and from tests; none may crash or produce an inconsistent grid.
    for (const auto &[w, h] : {std::pair{0, 0}, std::pair{1, 1}, std::pair{2, 3}, std::pair{3, 2}})
    {
        const auto grid = Kotoba::generateGrid(intersectingPool(), w, h, 6, 1000, kSeed);
        expectWellFormed(grid, w, h);
    }
}

TEST(KotobaCrossword, ZeroIterationBudgetPlacesOnlyTheSeedWord)
{
    const auto grid = Kotoba::generateGrid(intersectingPool(), 6, 6, 6, 0, kSeed);
    expectWellFormed(grid, 6, 6);
    EXPECT_LE(grid.placements.size(), 1u);
}

TEST(KotobaCrossword, PlacedWordsAreDistinct)
{
    const auto grid = Kotoba::generateGrid(intersectingPool(), 6, 6, 6, 1000, kSeed);
    for (size_t i = 0; i < grid.placements.size(); ++i)
    {
        for (size_t j = i + 1; j < grid.placements.size(); ++j)
        {
            EXPECT_NE(grid.placements[i].word.reading, grid.placements[j].word.reading)
                << "the same word was placed twice";
        }
    }
}

TEST(KotobaCrossword, EveryPlacementCarriesAClue)
{
    // A placement without a clue is an unanswerable square for the player.
    const auto grid = Kotoba::generateGrid(intersectingPool(), 6, 6, 6, 1000, kSeed);
    for (const auto &p : grid.placements)
    {
        EXPECT_FALSE(p.clue.empty()) << "no clue for " << p.word.reading;
    }
}
} // anonymous namespace
