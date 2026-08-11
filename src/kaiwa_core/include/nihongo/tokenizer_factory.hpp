/**
 * @file tokenizer_factory.hpp
 * @brief Runtime tokenizer selection with graceful fallback (#317).
 *
 * Every consumer used to construct MaxMatchTokenizer inline. With MeCab as
 * the preferred engine that choice becomes runtime state — which engine was
 * compiled in, whether the MeCab dictionary is on disk, whether it loads —
 * and four call sites each deciding that independently is four ways to drift.
 * The factory is the one place the decision lives.
 *
 * Selection, in order:
 *   1. tokenizer.engine = "maxmatch"  -> MaxMatch, always.
 *   2. tokenizer.engine = "mecab" or "auto" (default) -> MeCab when the
 *      engine was compiled in (KAIWA_WITH_MECAB), the dictionary directory
 *      exists, and the tagger actually loads. Anything short of that falls
 *      back to MaxMatch — a fresh install has no dictionary until the
 *      first-run download finishes, and lookups must work regardless.
 *
 * The precedence rule between the engines, decided here and relied on
 * everywhere: MECAB SEGMENTS; THE DEINFLECTION ENGINE EXPLAINS. MeCab's Token
 * output carries the same known/dict_id fields, filled from the same
 * ITokenizerDict, so the downstream lookup pipeline — stemmer fallback,
 * rule-chain deinflection, construction naming — is byte-for-byte the one
 * that ran before. MeCab's own lemma/reading features are deliberately never
 * read: two authorities on the base form is a class of confusing bug reports
 * (#317's risk list), so there is exactly one.
 *
 * Threading: as before — a tokenizer is built per call chain and not shared
 * across threads (see #328/#329 for why that discipline exists).
 */

#pragma once

#include "kaiwa_api.hpp"
#include "nihongo/tokenizer.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Grammar
{
class IUniDicSource;
}

namespace Tokenizer
{

/// Minimal segmentation interface — what every consumer actually calls.
/// Header-only on purpose, like ITokenizerDict: adapters derive across the
/// DLL boundary without an exported vtable.
class ITokenizer
{
  public:
    virtual ~ITokenizer() = default;

    virtual std::vector<Token> tokenize(std::string_view utf8) const = 0;
    virtual std::vector<std::string> words(std::string_view utf8) const = 0;

    /// Which engine this instance is — "mecab" or "maxmatch". For logs and
    /// diagnostics, so a bug report can say which segmentation produced it.
    virtual const char *engine() const = 0;
};

/**
 * @brief Build the preferred tokenizer for the current configuration.
 *
 * Never returns null and never throws: the MaxMatch fallback has no failure
 * mode. @p dict and @p morphSource must outlive the returned tokenizer,
 * exactly as they had to outlive an inline MaxMatchTokenizer.
 *
 * @param opts Applies to the MaxMatch engine (and its fallback role);
 *             MeCab has no equivalent switches and ignores it.
 */
KAIWA_API std::unique_ptr<ITokenizer> makeTokenizer(const ITokenizerDict &dict, Options opts,
                                                    const Grammar::IUniDicSource *morphSource = nullptr);

/// The dicdir makeTokenizer would use: <dict_dir>/unidic-mecab, or "" when
/// it is absent or incomplete. Exposed so the settings UI can say why MeCab
/// is or is not active.
KAIWA_API std::string mecabDictionaryDir();

} // namespace Tokenizer
