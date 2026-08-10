/**
 * @file mecab_tokenizer.hpp
 * @brief MeCab-backed tokenizer behind the existing Token interface (#317).
 *
 * MaxMatchTokenizer is dictionary-driven longest-match: the standard baseline
 * for any scriptio-continua language, and the layer that would port if the
 * tool grows past Japanese. MeCab is a CRF/Viterbi lattice analyser trained
 * on UniDic — Japanese-only, and measurably better at Japanese boundaries
 * (corpus F1 0.976 vs our 0.922 on the same gold sentences). This class is
 * the second implementation behind the same Token surface, so the choice
 * stays a build/runtime decision rather than an architecture.
 *
 * Only compiled when KAIWA_WITH_MECAB=ON; the vendored engine lives in
 * externals/mecab (BSD arm of its tri-licence).
 *
 * Segmentation convention: UniDic produces 短単位 (short units), which split
 * compounds the display should not — 日本語 arrives as 日本|語. The optional
 * merge step rejoins adjacent morphemes when their concatenation is a word
 * the dictionary knows AND the span contains kanji or katakana. The second
 * condition is what keeps particle runs apart: には is a JMdict entry, but
 * merging に+は would erase a boundary every gold segmentation wants.
 *
 * Threading: NOT thread-safe. A MeCab tagger keeps per-parse state, exactly
 * like MaxMatchTokenizer's construction pattern — build one per call chain,
 * do not share across threads (see #329 for how that goes).
 */

#pragma once

#include "kaiwa_api.hpp"
#include "nihongo/tokenizer.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Tokenizer
{

class KAIWA_API MeCabTokenizer
{
  public:
    struct Options
    {
        /// Directory holding sys.dic / matrix.bin / char.bin / unk.dic / dicrc.
        /// The updater can retain these from the UniDic download
        /// (dictionaries.UNIDIC.keep_mecab_dic); tests point at any dicdir.
        std::string dicdir;

        /// Rejoin short-unit morphemes into dictionary words (see file
        /// comment). Off gives raw UniDic segmentation.
        bool merge_compounds = true;

        /// Longest run of morphemes a single merge may consume.
        std::size_t max_merge_morphemes = 6;
    };

    /// @param dict Optional dictionary for the merge step and for filling
    ///        Token::dict_id / Token::known — the same ITokenizerDict the
    ///        max-match tokenizer uses. Without it, merging is disabled and
    ///        tokens carry known=false.
    explicit MeCabTokenizer(Options options, const ITokenizerDict *dict = nullptr);
    ~MeCabTokenizer();

    MeCabTokenizer(const MeCabTokenizer &) = delete;
    MeCabTokenizer &operator=(const MeCabTokenizer &) = delete;

    /// False when the tagger could not be created (missing or incompatible
    /// dictionary). error() then says why — as well as it can: in a static
    /// build MeCab's TLS error channel never initialises, so the engine's own
    /// message may degrade to "Unknown Error" with the dicdir appended by us.
    bool ok() const;
    const std::string &error() const;

    /// Same contract as MaxMatchTokenizer::tokenize — offsets in CODEPOINTS,
    /// [start,end), token texts concatenate back to the input.
    std::vector<Token> tokenize(std::string_view utf8) const;

    /// Surfaces only, in order. What the corpus harness scores.
    std::vector<std::string> words(std::string_view utf8) const;

  private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
};

} // namespace Tokenizer
