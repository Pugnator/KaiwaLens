/**
 * @file kotoba_sentence.hpp
 * @brief Sentence Builder round generation (#351).
 *
 * A Tatoeba sentence at the player's level is tokenized, its tiles shuffled,
 * and the player rebuilds the order with the English translation as the
 * prompt. This is where the tokenizer earns its keep as a teacher: the tiles
 * ARE the segmentation, so putting them back is practising exactly the
 * word-order knowledge reading requires.
 *
 * The answer key is the concatenation invariant: tokenizer output rebuilds
 * its input exactly, so an arrangement wins iff its tiles concatenate to the
 * original sentence. That makes the key engine-independent — MeCab and the
 * max-match fallback segment differently, and both segmentations are valid
 * puzzles over the same sentence. It also makes duplicate tiles (two は)
 * naturally interchangeable: any order that rebuilds the sentence is right.
 *
 * Pure half of the Crossword pattern: strings in, a Round out, deterministic
 * under a seed, no DB and no UI. Sentence picking (the ported #138 filter)
 * lives in the engine, where the corpus is.
 */

#pragma once

#include "kaiwa_api.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba::Sentence
{

struct Round
{
    /// The original sentence, exactly as stored (the answer).
    std::string sentence;
    /// English translation — the prompt.
    std::string translation;
    /// The tiles, shuffled. Concatenating them in the right order (plus
    /// @ref trailing) rebuilds @ref sentence.
    std::vector<std::string> tiles;
    /// Trailing punctuation (。！？…), auto-appended rather than tiled —
    /// its position is never the puzzle.
    std::string trailing;
    /// Tatoeba sentence id, for the record and future audio.
    uint32_t tatoebaId = 0;
};

/// Tile-count bounds. Below the floor there is nothing to rearrange; above
/// the ceiling the screen becomes a memory test rather than a grammar one.
inline constexpr std::size_t kMinTiles = 4;
inline constexpr std::size_t kMaxTiles = 12;

/**
 * @brief Build a round from an already-picked, already-tokenized sentence.
 *
 * Trailing punctuation tokens are stripped into @ref Round::trailing.
 * Refuses (nullopt) when the tile count leaves the bounds, when the tiles
 * do not rebuild the sentence (a tokenizer invariant violation — never
 * papered over), or when every arrangement is equivalent (all tiles equal).
 * The shuffle is seeded and re-drawn until it differs from the original
 * order, so a round never opens already solved.
 */
KAIWA_API std::optional<Round> buildRound(const std::string &sentence, const std::string &translation,
                                          const std::vector<std::string> &tokens, uint32_t tatoebaId,
                                          uint32_t seed);

/// True when @p order (indices into tiles, each used once) rebuilds the
/// sentence. Duplicate tiles make several orders correct; all of them pass.
KAIWA_API bool arrangementIsCorrect(const Round &round, const std::vector<int> &order);

} // namespace Kotoba::Sentence
