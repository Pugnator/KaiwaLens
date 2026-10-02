/**
 * @file tokenizer_factory.hh
 * @brief The tokenizer engine, built in one place (#317).
 *
 * Every consumer used to construct MaxMatchTokenizer inline; the factory is
 * the one place a tokenizer is made. Until spec 034 it chose between MeCab
 * (when its 1 GB dictionary was downloaded) and max-match; the own analyser
 * then matched MeCab on the boundary suite (spec 034 research R1-R3) and
 * MeCab left the application, so there is one engine and one way a line is
 * split on every install.
 *
 * The lines the application shows come from the scan (Segmenter::words);
 * this engine is what the scan falls back to, and what kaiwa_cli
 * --engine-tokens and the Lua `Tokenizer` table expose.
 *
 * Threading: a tokenizer is built per call chain and not shared across
 * threads (see #328/#329 for why that discipline exists).
 */

#pragma once

#include "kaiwa_api.hh"
#include "nihongo/tokenizer.hh"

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

    /// Which engine this instance is ("maxmatch"). For logs and
    /// diagnostics, so a bug report can say which segmentation produced it.
    virtual const char *engine() const = 0;
};

/**
 * @brief Build the tokenizer engine.
 *
 * Never returns null and never throws. @p dict and @p morphSource must
 * outlive the returned tokenizer, exactly as they had to outlive an inline
 * MaxMatchTokenizer.
 */
KAIWA_API std::unique_ptr<ITokenizer> makeTokenizer(const ITokenizerDict &dict, Options opts,
                                                    const Grammar::IUniDicSource *morphSource = nullptr);

} // namespace Tokenizer
