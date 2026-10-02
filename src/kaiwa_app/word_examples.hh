/**
 * @file word_examples.hh
 * @brief An example sentence as the card shows it: plain data, split out of
 *        kaiwa_snippet.hh so the card's drawing can take it without the
 *        snippet processor (spec 031 T016).
 */

#pragma once

#include <string>
#include <vector>

/// One word of an example sentence, as the tokenizer cut it and the
/// dictionary explains it. `lookup` is false for what the dictionary could
/// not place - punctuation, an unknown run - and such a token is only text.
struct ExampleToken
{
    std::string text;    ///< As written in the sentence.
    std::string word;    ///< The dictionary headword; empty unless `lookup`.
    std::string reading; ///< Its reading; equal to `word` for a kana word.
    std::string meaning; ///< Its first gloss.
    bool lookup = false;
    /// It counts toward what the learner knows of the sentence: a word, not
    /// a particle, the copula or punctuation (SentenceSearch.counted).
    bool counted = false;
    /// A counted word the learner knows (KnownWords); filled by the card each
    /// frame, so a word just added reads as known at once.
    bool known = false;
};

/// A corpus sentence with its translation and its words, so the card can
/// colour and explain it the way the popups do a captured line (field
/// report, 2026-09-25). `tokens` is empty when no tokenizer was at hand;
/// the sentence then reads as one plain run.
struct ExampleSentence
{
    std::string japanese;
    std::string translation; ///< English, or empty when the corpus has none.
    std::vector<ExampleToken> tokens;
};
