/**
 * @file kotoba_chain_puzzle.cc
 * @brief The Chain Puzzle's rules (D24; see the header).
 */

#include "nihongo/kotoba_chain_puzzle.hpp"

#include <algorithm>

namespace Kotoba::ChainPuzzle
{

using Jukugo::Edge;

Rules::Rules(Jukugo::Graph graph, uint32_t seed)
    : graph_(std::move(graph)), rng_(seed == 0 ? 1 : seed)
{
}

uint32_t Rules::nextRand()
{
    return Jukugo::nextRand32(rng_);
}

namespace
{
/// JLPT level as a number: 5 = N5 (easiest) … 1 = N1, 0 = unknown.
int levelOf(const std::string &jlpt)
{
    if (jlpt.size() == 2 && jlpt[0] == 'N' && jlpt[1] >= '1' && jlpt[1] <= '5')
    {
        return jlpt[1] - '0';
    }
    return 0;
}
} // namespace

std::vector<std::string> Rules::walk(int length, int levelFloor)
{
    // Start from a kanji with room to move; a hub with one partner makes
    // a corridor, not a walk.
    std::vector<std::string> starts;
    for (const auto &[kanji, outs] : graph_.rightOf)
    {
        if (graph_.degree(kanji) >= 2)
        {
            starts.push_back(kanji);
        }
    }
    if (starts.empty())
    {
        return {};
    }

    for (int attempt = 0; attempt < 400; ++attempt)
    {
        std::string cur = starts[nextRand() % starts.size()];
        std::vector<std::string> chain{cur};
        std::set<std::string> used{cur};
        while (static_cast<int>(chain.size()) < length + 1)
        {
            // Every unused neighbour, either direction — the puzzle
            // reads both ways, so the walk may too.
            std::vector<std::string> options;
            std::vector<std::string> easy;
            const auto consider = [&](const std::string &n, const Edge *edge)
            {
                if (used.contains(n))
                {
                    return;
                }
                options.push_back(n);
                if (levelFloor <= 0 || levelOf(edge->jlpt) >= levelFloor)
                {
                    easy.push_back(n);
                }
            };
            if (const auto it = graph_.rightOf.find(cur); it != graph_.rightOf.end())
            {
                for (const auto &n : it->second)
                {
                    consider(n, graph_.find(cur, n));
                }
            }
            if (const auto it = graph_.leftOf.find(cur); it != graph_.leftOf.end())
            {
                for (const auto &n : it->second)
                {
                    consider(n, graph_.find(n, cur));
                }
            }
            const auto &pool = easy.empty() ? options : easy;
            if (pool.empty())
            {
                break; // dead end; try another walk
            }
            cur = pool[nextRand() % pool.size()];
            chain.push_back(cur);
            used.insert(cur);
        }
        if (static_cast<int>(chain.size()) == length + 1)
        {
            return chain;
        }
    }
    return {};
}

bool Rules::generate(Puzzle &p, int length, int decoys, int levelFloor)
{
    const std::vector<std::string> solution = walk(length, levelFloor);
    if (solution.empty())
    {
        return false;
    }

    p = Puzzle{};
    p.seed = rng_;
    p.length = length;
    p.start = solution.front();
    p.end = p.start;
    p.required = length;

    for (std::size_t i = 1; i < solution.size(); ++i)
    {
        p.tray.push_back({solution[i], false, false});
    }

    // Decoys must be genuinely dead: a tile connected to NOTHING in the
    // puzzle's world cannot create a second solution, and cannot be
    // placed by accident either — the trap is that it LOOKS placeable
    // until you check, which is the puzzle asking you to know the word.
    if (decoys > 0)
    {
        std::set<std::string> world(solution.begin(), solution.end());
        std::vector<std::string> candidates;
        for (const auto &[kanji, outs] : graph_.rightOf)
        {
            if (world.contains(kanji))
            {
                continue;
            }
            const bool touches = std::any_of(world.begin(), world.end(),
                                             [&](const std::string &w) {
                                                 return graph_.find(kanji, w) != nullptr ||
                                                        graph_.find(w, kanji) != nullptr;
                                             });
            if (!touches)
            {
                candidates.push_back(kanji);
            }
        }
        for (int d = 0; d < decoys && !candidates.empty(); ++d)
        {
            const std::size_t at = nextRand() % candidates.size();
            p.tray.push_back({candidates[at], false, true});
            candidates.erase(candidates.begin() + static_cast<long long>(at));
        }
    }

    // Shuffle so the tray order says nothing about the solution.
    for (std::size_t i = p.tray.size(); i > 1; --i)
    {
        std::swap(p.tray[i - 1], p.tray[nextRand() % i]);
    }
    return true;
}

PlaceResult Rules::place(Puzzle &p, int tile, std::set<std::string> &everDiscovered)
{
    PlaceResult result;
    if (p.solved || tile < 0 || tile >= static_cast<int>(p.tray.size()) ||
        p.tray[static_cast<std::size_t>(tile)].placed)
    {
        return result;
    }
    const std::string &kanji = p.tray[static_cast<std::size_t>(tile)].kanji;

    // Whichever direction is a real word wins; the tile leads when both
    // are (the chain must extend, so the tile becomes the new end either
    // way — direction only decides which word was formed).
    const Edge *edge = graph_.find(kanji, p.end);
    if (edge == nullptr)
    {
        edge = graph_.find(p.end, kanji);
    }
    if (edge == nullptr)
    {
        // A wrong pair, remembered. Charged once (D5): the second
        // attempt at an answered question is a no-op.
        const std::string a = p.end + kanji;
        const std::string b = kanji + p.end;
        if (p.triedWords.contains(a) || p.triedWords.contains(b))
        {
            result.repeated = true;
            return result;
        }
        p.triedWords.insert(a);
        p.triedWords.insert(b);
        ++p.moves;
        ++p.mistakes;
        return result;
    }

    const bool discovered = everDiscovered.insert(edge->surface).second;
    result.placed = true;
    result.link = Link{edge->surface, edge->reading, edge->meaning, edge->jlpt, tile, discovered};
    p.tray[static_cast<std::size_t>(tile)].placed = true;
    p.chain.push_back(result.link);
    p.end = kanji;
    ++p.moves;

    // Solved when every REQUIRED tile is down; decoys stay in the tray
    // as the tiles that never belonged.
    const int placed = static_cast<int>(p.chain.size());
    if (placed >= p.required)
    {
        p.solved = true;
        result.solvedNow = true;
    }
    return result;
}

bool Rules::undo(Puzzle &p)
{
    if (p.chain.empty())
    {
        return false;
    }
    const Link last = p.chain.back();
    p.chain.pop_back();
    if (last.tile >= 0 && last.tile < static_cast<int>(p.tray.size()))
    {
        p.tray[static_cast<std::size_t>(last.tile)].placed = false;
    }
    // The end walks back to the tile the previous link spent — or to the
    // anchor when nothing is left.
    p.end = p.chain.empty() ? p.start
                            : p.tray[static_cast<std::size_t>(p.chain.back().tile)].kanji;
    p.solved = false;
    // Undo does NOT refund the move: the puzzle remembers what it cost
    // to find the answer, which is what makes par mean anything.
    return true;
}

void Rules::reset(Puzzle &p)
{
    for (auto &tile : p.tray)
    {
        tile.placed = false;
    }
    p.chain.clear();
    p.end = p.start;
    p.solved = false;
}

int Rules::hint(const Puzzle &p) const
{
    for (std::size_t i = 0; i < p.tray.size(); ++i)
    {
        if (p.tray[i].placed)
        {
            continue;
        }
        const std::string &k = p.tray[i].kanji;
        if (graph_.find(k, p.end) != nullptr || graph_.find(p.end, k) != nullptr)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Rules::solutionCount(const Puzzle &p, int cap) const
{
    std::vector<std::string> remaining;
    for (const auto &tile : p.tray)
    {
        if (!tile.placed && !tile.decoy)
        {
            remaining.push_back(tile.kanji);
        }
    }
    int found = 0;
    const auto walkAll = [&](auto &&self, const std::string &cur,
                             std::vector<std::string> &left) -> void
    {
        if (found >= cap)
        {
            return;
        }
        if (left.empty())
        {
            ++found;
            return;
        }
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            const std::string next = left[i];
            if (graph_.find(next, cur) == nullptr && graph_.find(cur, next) == nullptr)
            {
                continue;
            }
            std::vector<std::string> rest;
            rest.reserve(left.size() - 1);
            for (std::size_t j = 0; j < left.size(); ++j)
            {
                if (j != i)
                {
                    rest.push_back(left[j]);
                }
            }
            self(self, next, rest);
        }
    };
    walkAll(walkAll, p.end, remaining);
    return found;
}

} // namespace Kotoba::ChainPuzzle
