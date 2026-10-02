/**
 * @file segmenter.hh
 * @brief A line of Japanese as words: the one entry every surface that shows
 * words reads from.
 *
 * Until 2026-10-01 the OCR overlay read its words from the Lua scan
 * (`Stemmer.segment`) while the watch strip, the card's example sentences,
 * the card's own split of a looked-up snippet and kaiwa_cli --tokenize each
 * built the C++ tokenizer with options of their own: one sentence came out
 * three ways, and the CLI could not show what the overlay showed. Reported
 * on JLPTで「0点」になることがある？, which an old overlay read as
 * なるこ (鳴子, "clapper") | とがある.
 *
 * The words are the scan's: at each position the word a click there looks
 * up (`Stemmer.scanPrefix`), so what is shown and what is looked up agree.
 * Each known word's entry id is that of the dictionary form the scan
 * validated it with (食べたら → 食べる), which Lua reports; this side only
 * reads it. The tokenizer engine (tokenizer_factory.hh) is what the words
 * come from when the scan cannot run, with the one set of options defined
 * here.
 *
 * Threading: the scan runs under the Lua state lock; @p search is used
 * as the caller's lock on it allows (#328), exactly as the tokenizer was.
 */

#pragma once

#include "kaiwa_api.hh"
#include "dict_search.hh"
#include "nihongo/tokenizer.hh"
#include "nihongo/tokenizer_factory.hh"

#include <memory>
#include <string_view>
#include <vector>

namespace Segmenter
{
/**
 * @brief @p utf8 as words, covering it end to end: known words, and the text
 * no word takes (digits, latin, punctuation) as unknown runs between them.
 * Offsets are codepoints. Empty only for empty input or without JMdict.
 */
KAIWA_API std::vector<Tokenizer::Token> words(std::string_view utf8, Search::DictSearch &search);

/**
 * @brief The short units UniDic cuts @p utf8 into (自動販売機: 自動|販売|機),
 * each with the entry id JMdict gives it as written, for offering a
 * compound's parts after the compound (spec 015 B003, spec 032 T051).
 * The own analyser's units, on every install (spec 034 R6; until then they
 * were MeCab's, and installs without its dictionary offered no parts).
 * Empty when @p utf8 is one unit, and without UniDic in the corpus.
 */
KAIWA_API std::vector<Tokenizer::Token> parts(std::string_view utf8, Search::DictSearch &search);

/**
 * @brief The tokenizer engine, configured once: what words() falls back to,
 * and what kaiwa_cli --engine-tokens and the Lua `Tokenizer` table expose
 * for comparing engines. Not a second way to show a line; use words().
 *
 * The returned tokenizer refers to @p dict and to a UniDic source it owns,
 * so @p dict must outlive it, as with makeTokenizer.
 */
KAIWA_API std::unique_ptr<Tokenizer::ITokenizer> engine(const Tokenizer::ITokenizerDict &dict,
                                                        Search::DictSearch &search);
} // namespace Segmenter
