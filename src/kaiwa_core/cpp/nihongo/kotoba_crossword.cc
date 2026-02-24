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
#include <cctype>
#include <random>
#include <chrono>
#include <unordered_set>

namespace Kotoba
{

    /* ═══════════════════════════ Helpers ════════════════════════════════════ */

    /** Normalize a meaning string for dedup: lowercase, strip HTML, trim. */
    static std::string normalizeMeaning(const std::string &s)
    {
        std::string out;
        out.reserve(s.size());
        bool inTag = false;
        for (char c : s)
        {
            if (c == '<')
            {
                inTag = true;
                continue;
            }
            if (c == '>')
            {
                inTag = false;
                continue;
            }
            if (!inTag)
                out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        // Trim leading/trailing whitespace
        size_t start = out.find_first_not_of(" \t\r\n");
        if (start == std::string::npos)
            return "";
        size_t end = out.find_last_not_of(" \t\r\n");
        return out.substr(start, end - start + 1);
    }

    /** Split a UTF-8 string into individual codepoint strings. */
    static std::vector<std::string> splitKana(const std::string &s)
    {
        std::vector<std::string> chars;
        size_t i = 0;
        while (i < s.size())
        {
            size_t len = 1;
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c >= 0xF0)
                len = 4;
            else if (c >= 0xE0)
                len = 3;
            else if (c >= 0xC0)
                len = 2;
            if (i + len <= s.size())
                chars.push_back(s.substr(i, len));
            i += len;
        }
        return chars;
    }

    /** Decode a single UTF-8 codepoint starting at position i, advancing i. */
    static char32_t decodeUtf8Cp(const std::string &s, size_t &i)
    {
        unsigned char c = static_cast<unsigned char>(s[i]);
        char32_t cp = 0;
        size_t len = 1;
        if (c < 0x80)      { cp = c; }
        else if (c < 0xE0) { cp = c & 0x1F; len = 2; }
        else if (c < 0xF0) { cp = c & 0x0F; len = 3; }
        else               { cp = c & 0x07; len = 4; }
        for (size_t j = 1; j < len && i + j < s.size(); ++j)
            cp = (cp << 6) | (static_cast<unsigned char>(s[i + j]) & 0x3F);
        i += len;
        return cp;
    }

    /** Check whether every codepoint in a UTF-8 string is katakana
     *  (U+30A0–U+30FF) or prolonged sound mark (ー U+30FC). */
    static bool isAllKatakana(const std::string &s)
    {
        if (s.empty()) return false;
        for (size_t i = 0; i < s.size();)
        {
            char32_t cp = decodeUtf8Cp(s, i);
            // Katakana block: U+30A0–U+30FF, Katakana phonetic ext: U+31F0–U+31FF
            if (!((cp >= 0x30A0 && cp <= 0x30FF) || (cp >= 0x31F0 && cp <= 0x31FF)))
                return false;
        }
        return true;
    }

    /**
     * @brief Try to place a word on the grid, checking bounds and conflicts.
     * @return true if placement is valid and the word was placed.
     */
    static bool tryPlace(std::vector<std::vector<std::string>> &grid,
                         const std::vector<std::string> &kana,
                         int row, int col, Direction dir,
                         int width, int height)
    {
        int dr = (dir == Direction::Vertical) ? 1 : 0;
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
            const auto &cell = grid[r][c];
            if (!cell.empty() && cell != kana[k])
                return false;
        }

        // Check adjacency: the cell before the start and after the end shouldn't
        // already have content (to avoid words running together)
        int prevR = row - dr, prevC = col - dc;
        if (prevR >= 0 && prevC >= 0 && prevR < height && prevC < width && !grid[prevR][prevC].empty())
            return false;

        int nextR = row + dr * len, nextC = col + dc * len;
        if (nextR >= 0 && nextC >= 0 && nextR < height && nextC < width && !grid[nextR][nextC].empty())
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
    static void removePlacement(std::vector<std::vector<std::string>> &grid,
                                const Placement &p,
                                const std::vector<Placement> &others)
    {
        auto kana = splitKana(p.word.reading);
        int dr = (p.dir == Direction::Vertical) ? 1 : 0;
        int dc = (p.dir == Direction::Horizontal) ? 1 : 0;

        for (int k = 0; k < static_cast<int>(kana.size()); ++k)
        {
            int r = p.row + dr * k;
            int c = p.col + dc * k;

            // Check if any other placement uses this cell
            bool shared = false;
            for (const auto &o : others)
            {
                if (&o == &p)
                    continue;
                auto okana = splitKana(o.word.reading);
                int odr = (o.dir == Direction::Vertical) ? 1 : 0;
                int odc = (o.dir == Direction::Horizontal) ? 1 : 0;
                for (int j = 0; j < static_cast<int>(okana.size()); ++j)
                {
                    if (o.row + odr * j == r && o.col + odc * j == c)
                    {
                        shared = true;
                        break;
                    }
                }
                if (shared)
                    break;
            }
            if (!shared)
                grid[r][c].clear();
        }
    }

    /* ═══════════════════════════ Generator ══════════════════════════════════ */

    CrosswordGrid generateGrid(const std::vector<GameWord> &words,
                               int gridWidth, int gridHeight,
                               int targetWords, int maxIterations)
    {
        CrosswordGrid result;
        result.width = gridWidth;
        result.height = gridHeight;

        // Initialize empty grid
        result.cells.assign(gridHeight, std::vector<std::string>(gridWidth));
        result.userInput.assign(gridHeight, std::vector<std::string>(gridWidth));

        if (words.size() < 4)
        {
            LOG_INFO("generateGrid: need at least 4 words, got {}\n", words.size());
            return result;
        }

        // RNG for randomising word order and placement tie-breaking
        std::mt19937 rng(static_cast<unsigned>(
            std::chrono::steady_clock::now().time_since_epoch().count()));

        // Sort words by reading length (descending) — place longer words first.
        // Shuffle before stable-sorting so that words of the same length appear
        // in random order, producing a different grid layout each round.
        std::vector<const GameWord *> sorted;
        {
            std::unordered_set<std::string> seenReading;
            for (const auto &w : words)
            {
                // Only consider words that fit in the grid
                if (w.charCount >= 2 && w.charCount <= (std::max)(gridWidth, gridHeight))
                {
                    // Skip words with empty meanings — they can't serve as clues
                    if (w.meaning.empty())
                        continue;
                    // Skip words written entirely in katakana (loan words etc.)
                    if (isAllKatakana(w.reading))
                        continue;
                    // Pre-deduplicate by reading so no duplicate can reach placement
                    if (!seenReading.insert(w.reading).second)
                        continue;
                    sorted.push_back(&w);
                }
            }
        }
        std::shuffle(sorted.begin(), sorted.end(), rng);
        std::stable_sort(sorted.begin(), sorted.end(),
                         [](const GameWord *a, const GameWord *b)
                         { return a->charCount > b->charCount; });

        if (sorted.size() < 4)
        {
            LOG_INFO("generateGrid: not enough words that fit in {}x{}\n",
                     gridWidth, gridHeight);
            return result;
        }

        // Step 1: Place the first word horizontally, roughly centered
        {
            auto kana = splitKana(sorted[0]->reading);
            int startCol = (gridWidth - static_cast<int>(kana.size())) / 2;
            int startRow = gridHeight / 2;
            if (startCol < 0)
                startCol = 0;

            if (!tryPlace(result.cells, kana, startRow, startCol,
                          Direction::Horizontal, gridWidth, gridHeight))
            {
                LOG_INFO("generateGrid: failed to place first word\n");
                return result;
            }

            Placement p;
            p.word = *sorted[0];
            p.row = startRow;
            p.col = startCol;
            p.dir = Direction::Horizontal;
            p.clue = sorted[0]->meaning;
            result.placements.push_back(std::move(p));
        }

        // Step 2: For each subsequent word, try to intersect with placed words
        int iterations = 0;
        size_t wordIdx = 1;

        // Track placed readings to avoid duplicates
        std::unordered_set<std::string> placedReadings;
        placedReadings.insert(sorted[0]->reading);

        // Track placed meanings to avoid clue repetitions (normalized for robust matching)
        std::unordered_set<std::string> placedMeanings;
        {
            auto m = normalizeMeaning(sorted[0]->meaning);
            if (!m.empty())
                placedMeanings.insert(m);
        }

        // Track placed surfaces (kanji) to avoid synonyms with same kanji
        std::unordered_set<std::string> placedSurfaces;
        placedSurfaces.insert(sorted[0]->surface);

        // Helper: advance wordIdx and wrap around if needed
        auto advanceWordIdx = [&]() {
            wordIdx++;
            if (wordIdx >= sorted.size() &&
                static_cast<int>(result.placements.size()) < targetWords &&
                iterations < maxIterations)
            {
                std::shuffle(sorted.begin() + 1, sorted.end(), rng);
                wordIdx = 1;
            }
        };

        // Direction enforcement: when one direction is overrepresented,
        // skip candidates that would add to the imbalance.  Only relax
        // after cycling through all candidates without a valid preferred-
        // direction placement.
        int skippedForDirection = 0;

        while (static_cast<int>(result.placements.size()) < targetWords && wordIdx < sorted.size() && iterations < maxIterations)
        {
            iterations++;
            const GameWord *candidate = sorted[wordIdx];

            // Skip duplicate words (same reading already placed)
            if (placedReadings.count(candidate->reading))
            {
                advanceWordIdx();
                continue;
            }

            // Skip words with same surface (kanji form)
            if (placedSurfaces.count(candidate->surface))
            {
                advanceWordIdx();
                continue;
            }

            // Skip words with a meaning already used (avoids clue repetitions)
            auto normMeaning = normalizeMeaning(candidate->meaning);
            if (!normMeaning.empty() && placedMeanings.count(normMeaning))
            {
                advanceWordIdx();
                continue;
            }

            auto candKana = splitKana(candidate->reading);
            bool placed = false;

            // Count current direction balance to prefer the underrepresented one
            int hCount = 0, vCount = 0;
            for (const auto &pl : result.placements)
            {
                if (pl.dir == Direction::Horizontal) ++hCount;
                else ++vCount;
            }
            Direction preferredDir = (hCount <= vCount)
                                        ? Direction::Horizontal
                                        : Direction::Vertical;

            // Enforce preferred direction when imbalanced AND we haven't
            // exhausted all candidates without success.  This prevents
            // the algorithm from piling words in the same direction by
            // falling through to easy same-direction intersections.
            bool dirImbalanced = (result.placements.size() >= 2) &&
                                 (std::abs(hCount - vCount) >= 1) &&
                                 (skippedForDirection < static_cast<int>(sorted.size()));

            // Build placement order, prioritising intersections that
            // produce the underrepresented direction (i.e. prefer crossing
            // a word whose direction is opposite to what we need)
            std::vector<size_t> placedOrder(result.placements.size());
            for (size_t i = 0; i < placedOrder.size(); ++i)
                placedOrder[i] = i;
            std::shuffle(placedOrder.begin(), placedOrder.end(), rng);
            // Stable-sort so preferred-direction slots come first
            std::stable_sort(placedOrder.begin(), placedOrder.end(),
                             [&](size_t a, size_t b) {
                                 bool aGood = (result.placements[a].dir != preferredDir);
                                 bool bGood = (result.placements[b].dir != preferredDir);
                                 return aGood > bGood;
                             });

            for (size_t pi : placedOrder)
            {
                if (placed)
                    break;
                const auto &existing = result.placements[pi];
                auto existKana = splitKana(existing.word.reading);

                // New word direction is opposite to existing word's direction
                Direction newDir = (existing.dir == Direction::Horizontal)
                                       ? Direction::Vertical
                                       : Direction::Horizontal;

                // When direction is imbalanced, only allow placements in
                // the preferred direction — skip wrong-direction crossings
                if (dirImbalanced && newDir != preferredDir)
                    continue;

                // Find shared characters between candidate and existing
                for (int ci = 0; ci < static_cast<int>(candKana.size()); ++ci)
                {
                    if (placed)
                        break;
                    for (int ei = 0; ei < static_cast<int>(existKana.size()); ++ei)
                    {
                        if (candKana[ci] != existKana[ei])
                            continue;

                        // Compute placement position so the intersection aligns
                        int intersectRow = existing.row + ((existing.dir == Direction::Vertical) ? ei : 0);
                        int intersectCol = existing.col + ((existing.dir == Direction::Horizontal) ? ei : 0);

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
                            p.row = startRow;
                            p.col = startCol;
                            p.dir = newDir;
                            p.clue = candidate->meaning;
                            result.placements.push_back(std::move(p));
                            placedReadings.insert(candidate->reading);
                            placedSurfaces.insert(candidate->surface);
                            if (!normMeaning.empty())
                                placedMeanings.insert(normMeaning);
                            placed = true;
                        }
                        else
                        {
                            result.cells = gridBackup; // Restore
                        }
                    }
                }
            }

            // Track direction-forcing misses for relaxation
            if (!placed && dirImbalanced) {
                skippedForDirection++;
            } else if (placed) {
                skippedForDirection = 0;
            }

            advanceWordIdx();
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
