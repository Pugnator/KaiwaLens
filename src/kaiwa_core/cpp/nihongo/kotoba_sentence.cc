/**
 * @file kotoba_sentence.cc
 * @brief Sentence Builder round generator (#351).
 */

#include "nihongo/kotoba_sentence.hpp"

#include <algorithm>
#include <random>
#include <set>

namespace Kotoba::Sentence
{
namespace
{
/// Sentence-final punctuation that is auto-placed rather than tiled. Kept
/// to the characters that actually end Tatoeba sentences; anything else
/// (mid-sentence 、) stays a tile, because its position IS grammar.
bool isTrailingPunct(const std::string &token)
{
    static const std::set<std::string> kTrailing = {
        "。",                // 。
        "！",                // ！
        "？",                // ？
        "!",  "?", ".", "…", // …
    };
    return kTrailing.count(token) != 0;
}
} // namespace

std::optional<Round> buildRound(const std::string &sentence, const std::string &translation,
                                const std::vector<std::string> &tokens, uint32_t tatoebaId, uint32_t seed)
{
    if (sentence.empty() || tokens.empty())
    {
        return std::nullopt;
    }

    Round round;
    round.sentence = sentence;
    round.translation = translation;
    round.tatoebaId = tatoebaId;

    // Strip trailing punctuation tokens from the END only. 「今日は。」 has
    // one; 「え？そうですか。」 keeps the mid-sentence ？ as a tile.
    std::size_t end = tokens.size();
    while (end > 0 && isTrailingPunct(tokens[end - 1]))
    {
        --end;
    }
    for (std::size_t i = end; i < tokens.size(); ++i)
    {
        round.trailing += tokens[i];
    }
    round.tiles.assign(tokens.begin(), tokens.begin() + static_cast<std::ptrdiff_t>(end));

    if (round.tiles.size() < kMinTiles || round.tiles.size() > kMaxTiles)
    {
        return std::nullopt;
    }

    // The concatenation invariant is the answer key; verify it holds for
    // this input rather than trusting the caller's tokenizer blindly.
    std::string rebuilt;
    for (const auto &t : round.tiles)
    {
        rebuilt += t;
    }
    rebuilt += round.trailing;
    if (rebuilt != sentence)
    {
        return std::nullopt;
    }

    // All-identical tiles mean every arrangement wins — not a puzzle.
    const bool allEqual =
        std::all_of(round.tiles.begin(), round.tiles.end(), [&](const std::string &t) { return t == round.tiles[0]; });
    if (allEqual)
    {
        return std::nullopt;
    }

    // Shuffle until the visible order differs from the original. Bounded:
    // with >= 2 distinct tiles a differing permutation exists, but a tiny
    // tile count can draw the identity several times in a row.
    std::mt19937 rng(seed);
    const std::vector<std::string> original = round.tiles;
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        std::shuffle(round.tiles.begin(), round.tiles.end(), rng);
        if (round.tiles != original)
        {
            return round;
        }
    }
    return std::nullopt;
}

bool arrangementIsCorrect(const Round &round, const std::vector<int> &order)
{
    if (order.size() != round.tiles.size())
    {
        return false;
    }
    if (std::set<int>(order.begin(), order.end()).size() != order.size())
    {
        return false; // each tile used exactly once
    }

    std::string rebuilt;
    for (const int idx : order)
    {
        if (idx < 0 || idx >= static_cast<int>(round.tiles.size()))
        {
            return false;
        }
        rebuilt += round.tiles[static_cast<std::size_t>(idx)];
    }
    rebuilt += round.trailing;
    return rebuilt == round.sentence;
}

} // namespace Kotoba::Sentence
