/**
 * @file kotoba_crossword.hpp
 * @brief Mini crossword grid generator for ことばバトル.
 *
 * Internal header. Uses backtracking constraint-satisfaction to place
 * 4–8 kana words in a small grid (4×4 to 6×6) with shared-character
 * intersections. Japanese kana has a larger character set than English,
 * so intersections are rarer — the algorithm tolerates sparse layouts.
 */

#pragma once

#include <nihongo/kotoba_battle.hpp>
#include <cstddef>
#include <string>
#include <vector>

namespace Kotoba
{

/* ═══════════════════════════ Data Types ═════════════════════════════════ */

enum class Direction
{
    Horizontal,
    Vertical
};

/**
 * @brief A single word placement in the crossword grid.
 */
struct Placement
{
    GameWord word; // The vocabulary item
    int row = 0;   // Start row (0-indexed)
    int col = 0;   // Start column (0-indexed)
    Direction dir = Direction::Horizontal;
    std::string clue; // English definition (from word.meaning)
};

/**
 * @brief A generated crossword puzzle grid.
 */
struct CrosswordGrid
{
    int width = 0;
    int height = 0;

    /**
     * 2D kana grid: cells[row][col].
     * Empty string = blocked cell. Non-empty = a kana character.
     */
    std::vector<std::vector<std::string>> cells;

    /** User input per cell (same dimensions as cells). */
    std::vector<std::vector<std::string>> userInput;

    /** All placed words with positions and clues. */
    std::vector<Placement> placements;

    /** True when all non-blocked cells are correctly filled. */
    bool completed = false;
};

/**
 * @brief grid[row][col] (cells or userInput) at the signed coordinates the
 *        layout works in. The caller has checked them against the size.
 */
template <typename Grid> auto &cellAt(Grid &grid, int row, int col)
{
    return grid[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)];
}

/* ═══════════════════════════ Generator ══════════════════════════════════ */

/**
 * @brief Generate a crossword grid from a word pool.
 *
 * Backtracking approach:
 *  1. Sort words by reading length (descending).
 *  2. Place the longest word horizontally in the center.
 *  3. For each remaining word, try intersecting with an already-placed
 *     word at a shared kana character and alternating direction.
 *  4. Up to maxIterations backtrack attempts before stopping.
 *
 * @param words       Candidate words (at least 8 recommended).
 * @param gridWidth   Grid width (4–6).
 * @param gridHeight  Grid height (4–6).
 * @param targetWords Target number of words to place (4–8).
 * @param maxIterations Maximum backtracking iterations (default 1000).
 * @param seed        RNG seed. 0 (the default) seeds from the clock, which is
 *                    the historical behaviour; any other value makes the
 *                    generation reproducible. Needed to test a randomised
 *                    algorithm at all, and a precondition for a daily puzzle
 *                    that is the same for everyone (issue #298).
 * @return A CrosswordGrid with placements. Empty placements on failure.
 *
 * @note Words whose @ref GameWord::charCount is unset are measured from their
 *       reading rather than discarded — see the implementation.
 */
CrosswordGrid generateGrid(const std::vector<GameWord> &words, int gridWidth, int gridHeight, int targetWords = 6,
                           int maxIterations = 1000, unsigned seed = 0);

} // namespace Kotoba
