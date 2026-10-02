/**
 * @file tokenizer.hh
 * @brief Dictionary-based Japanese tokenizer (Maximum Matching / longest match).
 *
 * The algorithm is a pure function of a dictionary-membership interface
 * (@ref Tokenizer::ITokenizerDict), which makes @ref Tokenizer::MaxMatchTokenizer
 * fully unit-testable with an in-test mock — no database required. Real coverage
 * is provided by adapters over JmdictSearch / UniDicSearch (see tokenizer_dicts.cc).
 *
 * @see specs/013-maximum-matching-tokenizer/plan.md
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Forward declaration — avoid pulling in lemmatizer.hh everywhere tokenizer.hh is included.
namespace Grammar
{
class IUniDicSource;
}

namespace Tokenizer
{
/// Coarse Unicode class of a token's leading codepoint.
enum class CharClass
{
    Kanji,
    Hiragana,
    Katakana,
    Latin,
    Digit,
    Punctuation,
    Other
};

/// The class of codepoint @p c, as a token's @ref Token::klass carries it.
KAIWA_API CharClass classifyCodepoint(char32_t c);

/// A single token produced by the tokenizer.
struct Token
{
    std::string text;                     ///< UTF-8 surface form.
    std::size_t start = 0;                ///< Codepoint offset, inclusive.
    std::size_t end = 0;                  ///< Codepoint offset, exclusive.
    std::optional<std::uint32_t> dict_id; ///< Dictionary entry id when matched.
    std::string base;                     ///< The dictionary form a known word was validated with
                                          ///< (来たら: 来る); empty when it is the word itself.
    bool known = false;                   ///< True when matched in the dictionary.
    CharClass klass = CharClass::Other;   ///< Class of the leading codepoint.
};

/**
 * @brief Dictionary-membership abstraction — the only dependency of the algorithm.
 *
 * Header-only pure abstract (inline destructor) so mocks and adapters can derive
 * from it without needing an exported symbol across the DLL boundary.
 */
class ITokenizerDict
{
  public:
    virtual ~ITokenizerDict() = default;

    /// @return true if @p word is present in the dictionary.
    virtual bool contains(std::u32string_view word) const = 0;

    /// @return the dictionary entry id for @p word, or std::nullopt when unavailable.
    virtual std::optional<std::uint32_t> lookupId([[maybe_unused]] std::u32string_view word) const
    {
        return std::nullopt;
    }

    /// @return a relative frequency score for @p word (higher = more common); 0 if unknown.
    virtual std::uint32_t frequency([[maybe_unused]] std::u32string_view word) const
    {
        return 0;
    }
};

/// Tokenizer behaviour switches.
struct Options
{
    std::size_t max_word_length = 20; ///< Longest candidate match, in codepoints.
    bool bidirectional = false;       ///< Run forward+backward, keep the cleaner result.
    bool particle_aware = true;       ///< Do not let a match swallow a trailing particle.
    bool frequency_weighted = false;  ///< Prefer higher-frequency words when segmentations tie.
    /**
     * Re-segment every known all-hiragana JMDict token of two or more
     * characters that UniDic reads as several morphemes. Such tokens are often
     * verb chains (e.g. してい = し+て+い) mis-identified as kana-spelled nouns.
     * UniDic's min-cost lattice is the arbiter: a token it keeps whole
     * (ください, よろしく) is left alone. There is no check on what follows the
     * token; an earlier version of this comment claimed one (GRAMMAR-CPP-SWEEP
     * 2026-09-29, finding 5).
     *
     * Requires a @ref Grammar::IUniDicSource to be passed to the tokenizer constructor.
     * No-op when the source is null.
     */
    bool morph_recheck = false;
};

/**
 * @brief Maximum Matching (longest-match) Japanese tokenizer.
 *
 * Holds a reference to an @ref ITokenizerDict for the lifetime of the tokenizer.
 */
class KAIWA_API MaxMatchTokenizer
{
  public:
    explicit MaxMatchTokenizer(const ITokenizerDict &dict, Options opts = {});

    /**
     * @brief Constructor with an optional UniDic source for @ref Options::morph_recheck.
     * @param morphSource Pointer to a live @ref Grammar::IUniDicSource; may be null
     *   (in which case @ref Options::morph_recheck has no effect).
     */
    MaxMatchTokenizer(const ITokenizerDict &dict, Options opts, const Grammar::IUniDicSource *morphSource);

    /// Tokenize UTF-8 @p utf8 into tokens with codepoint offsets.
    std::vector<Token> tokenize(std::string_view utf8) const;

    /// Convenience: return only the token surface strings.
    std::vector<std::string> words(std::string_view utf8) const;

  private:
    const ITokenizerDict &dict_;
    Options opts_;
    const Grammar::IUniDicSource *morphSource_ = nullptr;
};
} // namespace Tokenizer
