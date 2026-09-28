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
#include <cstdint>
#include <optional>
#include <random>
#include <chrono>
#include <unordered_set>
#include <util/string_hash.hpp>

namespace Kotoba
{

/* ═══════════════════════════ Helpers ════════════════════════════════════ */
/** Extract byte value as unsigned integer for UTF-8 arithmetic. */
static constexpr uint32_t ubyte(char c) noexcept
{
    return static_cast<unsigned char>(c); // NOSONAR — UTF-8 decoding needs integer arithmetic, not std::byte
}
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
        {
            out += static_cast<char>(std::tolower(static_cast<int>(ubyte(c))));
        }
    }
    // Trim leading/trailing whitespace
    size_t start = out.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
    {
        return "";
    }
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
        if (auto c = ubyte(s[i]); c >= 0xF0)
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
        if (i + len <= s.size())
        {
            chars.push_back(s.substr(i, len));
        }
        i += len;
    }
    return chars;
}

/** Decode a single UTF-8 codepoint starting at position i, advancing i. */
static char32_t decodeUtf8Cp(const std::string &s, size_t &i)
{
    auto c = ubyte(s[i]);
    char32_t cp = 0;
    size_t len = 1;
    if (c < 0x80)
    {
        cp = c;
    }
    else if (c < 0xE0)
    {
        cp = c & 0x1F;
        len = 2;
    }
    else if (c < 0xF0)
    {
        cp = c & 0x0F;
        len = 3;
    }
    else
    {
        cp = c & 0x07;
        len = 4;
    }
    for (size_t j = 1; j < len && i + j < s.size(); ++j)
    {
        cp = (cp << 6) | (ubyte(s[i + j]) & 0x3F);
    }
    i += len;
    return cp;
}

/** Check whether every codepoint in a UTF-8 string is katakana
 *  (U+30A0–U+30FF) or prolonged sound mark (ー U+30FC). */
static bool isAllKatakana(const std::string &s)
{
    if (s.empty())
    {
        return false;
    }
    for (size_t i = 0; i < s.size();)
    {
        char32_t cp = decodeUtf8Cp(s, i);
        // Katakana block: U+30A0–U+30FF, Katakana phonetic ext: U+31F0–U+31FF
        if (!((cp >= 0x30A0 && cp <= 0x30FF) || (cp >= 0x31F0 && cp <= 0x31FF)))
        {
            return false;
        }
    }
    return true;
}

/**
 * @brief Try to place a word on the grid, checking bounds and conflicts.
 * @return true if placement is valid and the word was placed.
 */
static bool tryPlace(std::vector<std::vector<std::string>> &grid, const std::vector<std::string> &kana, int row,
                     int col, Direction dir, int width, int height)
{
    int dr = (dir == Direction::Vertical) ? 1 : 0;
    int dc = (dir == Direction::Horizontal) ? 1 : 0;
    auto len = static_cast<int>(kana.size());

    // Check bounds
    int endRow = row + dr * (len - 1);
    if (int endCol = col + dc * (len - 1); endRow >= height || endCol >= width || row < 0 || col < 0)
    {
        return false;
    }

    // Check each cell: must be empty OR match the character we want to place
    for (int k = 0; k < len; ++k)
    {
        int r = row + dr * k;
        int c = col + dc * k;
        const auto &cell = cellAt(grid, r, c);
        if (!cell.empty() && cell != kana[static_cast<std::size_t>(k)])
        {
            return false;
        }
    }

    // Check adjacency: the cell before the start and after the end shouldn't
    // already have content (to avoid words running together)
    int prevR = row - dr;
    if (int prevC = col - dc;
        prevR >= 0 && prevC >= 0 && prevR < height && prevC < width && !cellAt(grid, prevR, prevC).empty())
    {
        return false;
    }

    int nextR = row + dr * len;
    if (int nextC = col + dc * len;
        nextR >= 0 && nextC >= 0 && nextR < height && nextC < width && !cellAt(grid, nextR, nextC).empty())
    {
        return false;
    }

    // Place the word
    for (int k = 0; k < len; ++k)
    {
        int r = row + dr * k;
        int c = col + dc * k;
        cellAt(grid, r, c) = kana[static_cast<std::size_t>(k)];
    }
    return true;
}

/* ════════════════════════ Generator Helpers ═══════════════════════════ */

/** Build a filtered, shuffled, length-sorted candidate word list. */
static std::vector<const GameWord *> buildCandidateList(const std::vector<GameWord> &words, int gridWidth,
                                                        int gridHeight, std::mt19937 &rng)
{
    std::vector<const GameWord *> sorted;
    std::unordered_set<std::string, StringHash, std::equal_to<>> seenReading;
    int maxLen = (std::max)(gridWidth, gridHeight);

    for (const auto &w : words)
    {
        // charCount is populated by the caller and defaults to 0, so a caller
        // that builds GameWord without setting it had every word silently
        // rejected here and got an empty grid with no indication why. Measure
        // the reading instead of trusting a field that is easy to forget.
        const int length = w.charCount > 0 ? w.charCount : static_cast<int>(splitKana(w.reading).size());
        if (length < 2 || length > maxLen)
        {
            continue;
        }
        if (w.meaning.empty())
        {
            continue;
        }
        if (isAllKatakana(w.reading))
        {
            continue;
        }
        if (auto [_, inserted] = seenReading.insert(w.reading); !inserted)
        {
            continue;
        }
        sorted.push_back(&w);
    }

    std::shuffle(sorted.begin(), sorted.end(), rng);
    // Longest first. Derived the same way as the filter above, so a caller
    // that left charCount unset still gets a genuine length ordering rather
    // than an all-zero comparison that leaves the shuffle order untouched.
    const auto lengthOf = [](const GameWord *w)
    { return w->charCount > 0 ? w->charCount : static_cast<int>(splitKana(w->reading).size()); };
    std::stable_sort(sorted.begin(), sorted.end(),
                     [&lengthOf](const GameWord *a, const GameWord *b) { return lengthOf(a) > lengthOf(b); });
    return sorted;
}

/** Check if a candidate duplicates an already-placed reading, surface, or meaning. */
static bool isDuplicateCandidate(const GameWord &candidate, const std::string &normMeaning,
                                 const std::unordered_set<std::string, StringHash, std::equal_to<>> &placedReadings,
                                 const std::unordered_set<std::string, StringHash, std::equal_to<>> &placedSurfaces,
                                 const std::unordered_set<std::string, StringHash, std::equal_to<>> &placedMeanings)
{
    if (placedReadings.contains(candidate.reading))
    {
        return true;
    }
    if (placedSurfaces.contains(candidate.surface))
    {
        return true;
    }
    if (!normMeaning.empty() && placedMeanings.contains(normMeaning))
    {
        return true;
    }
    return false;
}

/** Build a randomised placement-index order favouring the underrepresented
 *  direction, and compute direction-balance metadata. */
struct DirectionInfo
{
    Direction preferred;
    bool imbalanced;
    std::vector<size_t> order;
};

static DirectionInfo buildDirectionInfo(const std::vector<Placement> &placements, int skippedForDirection,
                                        int sortedSize, std::mt19937 &rng)
{
    int hCount = 0;
    int vCount = 0;
    for (const auto &pl : placements)
    {
        if (pl.dir == Direction::Horizontal)
        {
            ++hCount;
        }
        else
        {
            ++vCount;
        }
    }

    DirectionInfo di;
    di.preferred = (hCount <= vCount) ? Direction::Horizontal : Direction::Vertical;
    di.imbalanced = (placements.size() >= 2) && (std::abs(hCount - vCount) >= 1) && (skippedForDirection < sortedSize);

    di.order.resize(placements.size());
    for (size_t i = 0; i < di.order.size(); ++i)
    {
        di.order[i] = i;
    }
    std::shuffle(di.order.begin(), di.order.end(), rng);
    std::stable_sort(di.order.begin(), di.order.end(),
                     [&](size_t a, size_t b)
                     {
                         bool aGood = (placements[a].dir != di.preferred);
                         bool bGood = (placements[b].dir != di.preferred);
                         return aGood && !bGood;
                     });
    return di;
}

/** Try to place a candidate at a single intersection point.
 *  Returns a Placement on success, or std::nullopt on failure. */
static std::optional<Placement> tryPlaceAtIntersection(std::vector<std::vector<std::string>> &cells,
                                                       const Placement &existing, const GameWord &candidate,
                                                       const std::vector<std::string> &candKana,
                                                       const std::vector<std::string> &existKana, Direction newDir,
                                                       int ci, int ei, int gridWidth, int gridHeight)
{
    if (candKana[static_cast<std::size_t>(ci)] != existKana[static_cast<std::size_t>(ei)])
    {
        return std::nullopt;
    }

    int intersectRow = existing.row + ((existing.dir == Direction::Vertical) ? ei : 0);
    int intersectCol = existing.col + ((existing.dir == Direction::Horizontal) ? ei : 0);

    int startRow = (newDir == Direction::Vertical) ? intersectRow - ci : intersectRow;
    int startCol = (newDir == Direction::Vertical) ? intersectCol : intersectCol - ci;

    auto gridBackup = cells;
    if (!tryPlace(cells, candKana, startRow, startCol, newDir, gridWidth, gridHeight))
    {
        cells = gridBackup;
        return std::nullopt;
    }

    Placement p;
    p.word = candidate;
    p.row = startRow;
    p.col = startCol;
    p.dir = newDir;
    p.clue = candidate.meaning;
    return p;
}

/** Try all kana intersections between a candidate and a single existing placement.
 *  Returns a Placement on success, or std::nullopt on failure. */
static std::optional<Placement> tryIntersectWithPlacement(std::vector<std::vector<std::string>> &cells,
                                                          const Placement &existing, const GameWord &candidate,
                                                          const std::vector<std::string> &candKana, Direction newDir,
                                                          int gridWidth, int gridHeight)
{
    auto existKana = splitKana(existing.word.reading);
    for (int ci = 0; ci < static_cast<int>(candKana.size()); ++ci)
    {
        for (int ei = 0; ei < static_cast<int>(existKana.size()); ++ei)
        {
            auto result = tryPlaceAtIntersection(cells, existing, candidate, candKana, existKana, newDir, ci, ei,
                                                 gridWidth, gridHeight);
            if (result)
            {
                return result;
            }
        }
    }
    return std::nullopt;
}

/** Try to place a candidate word by intersecting with already-placed words.
 *  Returns the new Placement on success, or std::nullopt on failure. */
static std::optional<Placement> tryIntersectCandidate(std::vector<std::vector<std::string>> &cells,
                                                      const std::vector<Placement> &placements,
                                                      const GameWord &candidate,
                                                      const std::vector<std::string> &candKana,
                                                      const DirectionInfo &dirInfo, int gridWidth, int gridHeight)
{
    for (size_t pi : dirInfo.order)
    {
        const auto &existing = placements[pi];

        Direction newDir = (existing.dir == Direction::Horizontal) ? Direction::Vertical : Direction::Horizontal;

        if (dirInfo.imbalanced && newDir != dirInfo.preferred)
        {
            continue;
        }

        if (auto result =
                tryIntersectWithPlacement(cells, existing, candidate, candKana, newDir, gridWidth, gridHeight))
        {
            return result;
        }
    }
    return std::nullopt;
}

/* ═══════════════════════════ Generator ══════════════════════════════════ */

CrosswordGrid generateGrid(const std::vector<GameWord> &words, int gridWidth, int gridHeight, int targetWords,
                           int maxIterations, unsigned seed)
{
    CrosswordGrid result;
    result.width = gridWidth;
    result.height = gridHeight;

    // Initialize empty grid
    result.cells.assign(static_cast<std::size_t>(gridHeight),
                        std::vector<std::string>(static_cast<std::size_t>(gridWidth)));
    result.userInput.assign(static_cast<std::size_t>(gridHeight),
                            std::vector<std::string>(static_cast<std::size_t>(gridWidth)));

    if (words.size() < 4)
    {
        LOG_INFO("generateGrid: need at least 4 words, got {}\n", words.size());
        return result;
    }

    // seed == 0 keeps the historical clock-seeded behaviour; anything else
    // makes a run reproducible, which is what lets this be tested at all.
    std::mt19937 rng(seed != 0 ? seed
                               : static_cast<unsigned>(std::chrono::steady_clock::now().time_since_epoch().count()));

    auto sorted = buildCandidateList(words, gridWidth, gridHeight, rng);

    if (sorted.size() < 4)
    {
        LOG_INFO("generateGrid: not enough words that fit in {}x{}\n", gridWidth, gridHeight);
        return result;
    }

    // Step 1: Place the first word horizontally, roughly centered
    {
        auto kana = splitKana(sorted[0]->reading);
        int startCol = (gridWidth - static_cast<int>(kana.size())) / 2;
        int startRow = gridHeight / 2;
        if (startCol < 0)
        {
            startCol = 0;
        }

        if (!tryPlace(result.cells, kana, startRow, startCol, Direction::Horizontal, gridWidth, gridHeight))
        {
            LOG_INFO("generateGrid: failed to place first word\n");
            return result;
        }

        Placement p;
        p.word = *sorted[0];
        p.row = startRow;
        p.col = startCol;
        p.dir = Direction::Horizontal; //-V1048
        p.clue = sorted[0]->meaning;
        result.placements.push_back(std::move(p));
    }

    // Step 2: Try to intersect each subsequent word with placed words
    int iterations = 0;
    size_t wordIdx = 1;

    std::unordered_set<std::string, StringHash, std::equal_to<>> placedReadings;
    placedReadings.insert(sorted[0]->reading);

    std::unordered_set<std::string, StringHash, std::equal_to<>> placedMeanings;
    {
        auto m = normalizeMeaning(sorted[0]->meaning);
        if (!m.empty())
        {
            placedMeanings.insert(m);
        }
    }

    std::unordered_set<std::string, StringHash, std::equal_to<>> placedSurfaces;
    placedSurfaces.insert(sorted[0]->surface);

    auto advanceWordIdx = [&]()
    {
        wordIdx++;
        if (wordIdx >= sorted.size() && static_cast<int>(result.placements.size()) < targetWords &&
            iterations < maxIterations)
        {
            std::shuffle(sorted.begin() + 1, sorted.end(), rng);
            wordIdx = 1;
        }
    };

    int skippedForDirection = 0;

    while (static_cast<int>(result.placements.size()) < targetWords && wordIdx < sorted.size() &&
           iterations < maxIterations)
    {
        iterations++;
        const GameWord *candidate = sorted[wordIdx];

        auto normMeaning = normalizeMeaning(candidate->meaning);
        if (isDuplicateCandidate(*candidate, normMeaning, placedReadings, placedSurfaces, placedMeanings))
        {
            advanceWordIdx();
            continue;
        }

        auto candKana = splitKana(candidate->reading);

        auto dirInfo = buildDirectionInfo(result.placements, skippedForDirection, static_cast<int>(sorted.size()), rng);

        if (auto placement = tryIntersectCandidate(result.cells, result.placements, *candidate, candKana, dirInfo,
                                                   gridWidth, gridHeight);
            placement)
        {
            result.placements.push_back(std::move(*placement));
            placedReadings.insert(candidate->reading);
            placedSurfaces.insert(candidate->surface);
            if (!normMeaning.empty())
            {
                placedMeanings.insert(normMeaning);
            }
            skippedForDirection = 0;
        }
        else if (dirInfo.imbalanced)
        {
            skippedForDirection++;
        }

        advanceWordIdx();
    }

    LOG_INFO("generateGrid: placed {}/{} words in {}x{} ({} iterations)\n", result.placements.size(), targetWords,
             gridWidth, gridHeight, iterations);

    if (result.placements.size() < 4)
    {
        result.placements.clear();
        result.cells.assign(static_cast<std::size_t>(gridHeight),
                            std::vector<std::string>(static_cast<std::size_t>(gridWidth)));
        LOG_INFO("generateGrid: insufficient placements, returning empty\n");
    }

    return result;
}

} // namespace Kotoba
