/**
 * @file sentence_search.hh
 * @brief What `sentences/sentence_search.lua` says of a sentence's words,
 *        read for C++ (spec 032 T060, T061).
 *
 * Which words count toward a sentence's known share, and the order to offer
 * sentences in, are Lua's (AGENTS.md); this bridge carries them across with
 * the learner's KnownWords as the known set. It holds no rule of its own.
 *
 * Threading: each call takes the Lua lock for itself.
 */

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "kaiwa_api.hh"

namespace Nihongo::SentenceSearch
{
/// A word of a sentence: its dictionary form and reading; `entry` false for
/// a word the dictionary could not place.
struct Word
{
    std::string plainForm;
    std::string reading;
    bool entry = true;
};

/// For each of @p words, whether it counts toward the known share
/// (SentenceSearch.counted): particles, the copula and punctuation do not.
KAIWA_API std::vector<bool> counted(const std::vector<Word> &words);

/// The order to offer @p sentences in (SentenceSearch.rank), against the
/// learner's known words: i+1 first, then the known share nearest the
/// target, then shorter. Indexes into @p sentences; @p lengths are their
/// lengths in characters.
KAIWA_API std::vector<std::size_t> rank(const std::vector<std::vector<Word>> &sentences,
                                        const std::vector<std::size_t> &lengths);
} // namespace Nihongo::SentenceSearch
