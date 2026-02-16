/**
 * @file kotoba_crossword.cc
 * @brief Backtracking crossword grid generator for kana words.
 *
 * T047: Places words in a small grid (4–6 cells per side) by finding
 * shared kana characters between placed and new words, alternating
 * direction (H/V). Uses up to maxIterations backtrack attempts.
 */

#include "kotoba_crossword.hpp"
#include "logger/log.hpp"

#include <algorithm>
#include <random>
#include <chrono>
#include <unordered_set>

namespace Kotoba {

/* ═══════════════════════════ Helpers ════════════════════════════════════ */

/** Split a UTF-8 string into individual codepoint strings. */
static std::vector<std::string> splitKana(const std::string& s)
{
    std::vector<std::string> chars;
    size_t i = 0;
    while (i < s.size())
    {
        size_t len = 1;
        unsigned char c = static_cast<unsigned char>(s[i]);
        if      (c >= 0xF0) len = 4;
        else if (c >= 0xE0) len = 3;
        else if (c >= 0xC0) len = 2;
        if (i + len <= s.size())
            chars.push_back(s.substr(i, len));
        i += len;
    }
    return chars;
}

/**
 * @brief Try to place a word on the grid, checking bounds and conflicts.
 * @return true if placement is valid and the word was placed.
 */
static bool tryPlace(std::vector<std::vector<std::string>>& grid,
                     const std::vector<std::string>& kana,
                     int row, int col, Direction dir,
                     int width, int height)
{
    int dr = (dir == Direction::Vertical)   ? 1 : 0;
    int dc = (dir == Direction::Horizontal) ? 1 : 0;
    int len = static_cast<int>(kana.size());

    // Check bounds
    int endRow = row + dr * (len - 1);
    int endCol = col + dc * (len - 1);
    if (endRow >= height || endCol >= width || row < 0 || col < 0)
        return false;

    // Check each cell: must be empty OR match the character we want to place
    for (int k = 0; k < len; ++k)
    {
        int r = row + dr * k;
        int c = col + dc * k;
        const auto& cell = grid[r][c];
        if (!cell.empty() && cell != kana[k])
            return false;
    }

    // Check adjacency: the cell before the start and after the end shouldn't
    // already have content (to avoid words running together)
    int prevR = row - dr, prevC = col - dc;
    if (prevR >= 0 && prevC >= 0 && prevR < height && prevC < width
        && !grid[prevR][prevC].empty())
        return false;

    int nextR = row + dr * len, nextC = col + dc * len;
    if (nextR >= 0 && nextC >= 0 && nextR < height && nextC < width
        && !grid[nextR][nextC].empty())
        return false;

    // Place the word
    for (int k = 0; k < len; ++k)
    {
        int r = row + dr * k;
        int c = col + dc * k;
        grid[r][c] = kana[k];
    }
    return true;
}

/** Remove a previously placed word from the grid (only clears cells that
 *  aren't shared with another placement). */
static void removePlacement(std::vector<std::vector<std::string>>& grid,
                            const Placement& p,
                            const std::vector<Placement>& others)
{
    auto kana = splitKana(p.word.reading);
    int dr = (p.dir == Direction::Vertical)   ? 1 : 0;
    int dc = (p.dir == Direction::Horizontal) ? 1 : 0;

    for (int k = 0; k < static_cast<int>(kana.size()); ++k)
    {
        int r = p.row + dr * k;
        int c = p.col + dc * k;

        // Check if any other placement uses this cell
        bool shared = false;
        for (const auto& o : others)
        {
            if (&o == &p) continue;
            auto okana = splitKana(o.word.reading);
            int odr = (o.dir == Direction::Vertical)   ? 1 : 0;
            int odc = (o.dir == Direction::Horizontal) ? 1 : 0;
            for (int j = 0; j < static_cast<int>(okana.size()); ++j)
            {
                if (o.row + odr * j == r && o.col + odc * j == c)
                {
                    shared = true;
                    break;
                }
            }
            if (shared) break;
        }
        if (!shared)
            grid[r][c].clear();
    }
}

/* ═══════════════════════════ Generator ══════════════════════════════════ */

CrosswordGrid generateGrid(const std::vector<GameWord>& words,
                           int gridWidth, int gridHeight,
                           int targetWords, int maxIterations)
{
    CrosswordGrid result;
    result.width  = gridWidth;
    result.height = gridHeight;

    // Initialize empty grid
    result.cells.assign(gridHeight, std::vector<std::string>(gridWidth));
    result.userInput.assign(gridHeight, std::vector<std::string>(gridWidth));

    if (words.size() < 4)
    {
        LOG_INFO("generateGrid: need at least 4 words, got {}\n", words.size());
        return result;
    }

    // Sort words by reading length (descending) — place longer words first
    std::vector<const GameWord*> sorted;
    for (const auto& w : words)
    {
        // Only consider words that fit in the grid
        if (w.charCount >= 2 && w.charCount <= (std::max)(gridWidth, gridHeight))
            sorted.push_back(&w);
    }
    std::sort(sorted.begin(), sorted.end(),
        [](const GameWord* a, const GameWord* b)
        { return a->charCount > b->charCount; });

    if (sorted.size() < 4)
    {
        LOG_INFO("generateGrid: not enough words that fit in {}x{}\n",
                 gridWidth, gridHeight);
        return result;
    }

    // RNG for tie-breaking
    std::mt19937 rng(static_cast<unsigned>(
        std::chrono::steady_clock::now().time_since_epoch().count()));

    // Step 1: Place the first word horizontally, roughly centered
    {
        auto kana = splitKana(sorted[0]->reading);
        int startCol = (gridWidth - static_cast<int>(kana.size())) / 2;
        int startRow = gridHeight / 2;
        if (startCol < 0) startCol = 0;

        if (!tryPlace(result.cells, kana, startRow, startCol,
                      Direction::Horizontal, gridWidth, gridHeight))
        {
            LOG_INFO("generateGrid: failed to place first word\n");
            return result;
        }

        Placement p;
        p.word = *sorted[0];
        p.row  = startRow;
        p.col  = startCol;
        p.dir  = Direction::Horizontal;
        p.clue = sorted[0]->meaning;
        result.placements.push_back(std::move(p));
    }

    // Step 2: For each subsequent word, try to intersect with placed words
    int iterations = 0;
    size_t wordIdx = 1;

    // Track placed readings to avoid duplicates
    std::unordered_set<std::string> placedReadings;
    placedReadings.insert(sorted[0]->reading);

    while (static_cast<int>(result.placements.size()) < targetWords
           && wordIdx < sorted.size()
           && iterations < maxIterations)
    {
        iterations++;
        const GameWord* candidate = sorted[wordIdx];

        // Skip duplicate words (same reading already placed)
        if (placedReadings.count(candidate->reading))
        {
            wordIdx++;
            continue;
        }

        auto candKana = splitKana(candidate->reading);
        bool placed = false;

        // Try each placed word for intersection
        // Shuffle placement order for variety
        std::vector<size_t> placedOrder(result.placements.size());
        for (size_t i = 0; i < placedOrder.size(); ++i) placedOrder[i] = i;
        std::shuffle(placedOrder.begin(), placedOrder.end(), rng);

        for (size_t pi : placedOrder)
        {
            if (placed) break;
            const auto& existing = result.placements[pi];
            auto existKana = splitKana(existing.word.reading);

            // New word direction is opposite to existing word's direction
            Direction newDir = (existing.dir == Direction::Horizontal)
                ? Direction::Vertical : Direction::Horizontal;

            // Find shared characters between candidate and existing
            for (int ci = 0; ci < static_cast<int>(candKana.size()); ++ci)
            {
                if (placed) break;
                for (int ei = 0; ei < static_cast<int>(existKana.size()); ++ei)
                {
                    if (candKana[ci] != existKana[ei]) continue;

                    // Compute placement position so the intersection aligns
                    int intersectRow = existing.row
                        + ((existing.dir == Direction::Vertical) ? ei : 0);
                    int intersectCol = existing.col
                        + ((existing.dir == Direction::Horizontal) ? ei : 0);

                    int startRow, startCol;
                    if (newDir == Direction::Vertical)
                    {
                        startRow = intersectRow - ci;
                        startCol = intersectCol;
                    }
                    else
                    {
                        startRow = intersectRow;
                        startCol = intersectCol - ci;
                    }

                    // Save grid state, attempt placement
                    auto gridBackup = result.cells;
                    if (tryPlace(result.cells, candKana, startRow, startCol,
                                 newDir, gridWidth, gridHeight))
                    {
                        Placement p;
                        p.word = *candidate;
                        p.row  = startRow;
                        p.col  = startCol;
                        p.dir  = newDir;
                        p.clue = candidate->meaning;
                        result.placements.push_back(std::move(p));
                        placedReadings.insert(candidate->reading);
                        placed = true;
                    }
                    else
                    {
                        result.cells = gridBackup; // Restore
                    }
                }
            }
        }

        wordIdx++;

        // If we've exhausted all candidates but haven't reached target,
        // wrap around and try remaining words again (with different placement combos)
        if (wordIdx >= sorted.size()
            && static_cast<int>(result.placements.size()) < targetWords
            && iterations < maxIterations)
        {
            // Shuffle for different attempt order
            std::shuffle(sorted.begin() + 1, sorted.end(), rng);
            wordIdx = 1;
        }
    }

    LOG_INFO("generateGrid: placed {}/{} words in {}x{} ({} iterations)\n",
             result.placements.size(), targetWords, gridWidth, gridHeight, iterations);

    // If we placed fewer than 4 words, consider it a failure
    if (result.placements.size() < 4)
    {
        result.placements.clear();
        result.cells.assign(gridHeight, std::vector<std::string>(gridWidth));
        LOG_INFO("generateGrid: insufficient placements, returning empty\n");
    }

    return result;
}

} // namespace Kotoba

