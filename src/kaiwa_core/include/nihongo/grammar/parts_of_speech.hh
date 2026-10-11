/**
 * @file parts_of_speech.hh
 * @brief What class of word JMdict and UniDic say an entry is, from
 *        `grammar/parts_of_speech.lua`, read for C++ (spec 015 C003).
 *
 * Every language rule lives in Lua (AGENTS.md). This bridge carries the
 * answers across and holds no list of its own.
 *
 * Same threading contract as the stemmer: each call takes the Lua lock for
 * itself. A Lua error is logged and answers as if no rule matched.
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "kaiwa_api.hh"

namespace Grammar::PartsOfSpeech
{
/// A JMdict POS, as text ("Godan verb with 'ku' ending") or a bare code
/// ("adj-na"), to its class label ("Godan verb"); "Unknown" for nothing, the
/// text itself when no rule names it.
KAIWA_API std::string fromJmdict(const std::string &posText);

/// A UniDic morpheme's 品詞, 活用型 and lemma to the same labels; the 品詞
/// itself when no rule names it.
KAIWA_API std::string fromUnidic(const std::string &pos1, const std::string &conjugationType, const std::string &lemma);

/// Candidate kinds are transported as WordAnalyzer's enum values; Lua
/// owns every class label, compatibility rule and linguistic score.
KAIWA_API std::string candidateLabel(int32_t kind);
KAIWA_API bool compatible(int32_t kind, const std::string &label);
KAIWA_API int32_t jmdictScore(int32_t kind, const std::string &label);
KAIWA_API int32_t jmdictPriority(const std::string &label);
KAIWA_API int32_t unidicScore(int32_t kind, const std::string &pos, const std::string &conjugation);
KAIWA_API std::string unidicLemma(int32_t kind, const std::string &surface, const std::string &pos,
                                  const std::string &lemma);
KAIWA_API std::string suruCandidate(const std::string &surface);
KAIWA_API std::string suruCompoundStem(const std::string &surface);
KAIWA_API bool suruNoun(const std::string &pos);

/// Whether the two dictionaries agree on what an entry is.
struct Comparison
{
    bool agree = true;  ///< false only when both name a class, and different ones
    std::string jmdict; ///< the first of the entry's JMdict POS that names a class
    std::string unidic; ///< UniDic's class
};

/// One of UniDic's rows for a word, as compare() reads it.
struct Morpheme
{
    std::string pos1;            ///< 品詞
    std::string conjugationType; ///< 活用型
    std::string conjugationForm; ///< 活用形: only base-form rows are compared
    std::string lemma;
};

/// All of an entry's JMdict POS texts against UniDic's rows for the word,
/// cheapest first; which rows count is the module's to say.
KAIWA_API Comparison compare(const std::vector<std::string> &jmdictTexts, const std::vector<Morpheme> &morphemes);
} // namespace Grammar::PartsOfSpeech
