/**
 * @file tokenizer.hpp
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

#include "kaiwa_api.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Forward declaration — avoid pulling in lemmatizer.hpp everywhere tokenizer.hpp is included.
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

  /// A single token produced by the tokenizer.
  struct Token
  {
    std::string text;                     ///< UTF-8 surface form.
    std::size_t start = 0;                ///< Codepoint offset, inclusive.
    std::size_t end = 0;                  ///< Codepoint offset, exclusive.
    std::optional<std::uint32_t> dict_id; ///< Dictionary entry id when matched.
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
    virtual std::optional<std::uint32_t> lookupId(std::u32string_view word) const
    {
      return std::nullopt;
    }

    /// @return a relative frequency score for @p word (higher = more common); 0 if unknown.
    virtual std::uint32_t frequency(std::u32string_view word) const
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
     * Re-segment all-hiragana JMDict tokens that are immediately followed by a
     * verb auxiliary (る/ます/た/て/ない). Such tokens are very likely verb chains
     * (e.g. してい = し+て+い) mis-identified as kana-spelled nouns. When enabled,
     * the span is re-analyzed via a UniDic min-cost lattice and the result replaces
     * the original token when UniDic finds a multi-morpheme split.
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
    MaxMatchTokenizer(const ITokenizerDict &dict, Options opts,
                      const Grammar::IUniDicSource *morphSource);

    /// Tokenize UTF-8 @p utf8 into tokens with codepoint offsets.
    std::vector<Token> tokenize(std::string_view utf8) const;

    /// Convenience: return only the token surface strings.
    std::vector<std::string> words(std::string_view utf8) const;

  private:
    const ITokenizerDict &dict_;
    Options opts_;
    const Grammar::IUniDicSource *morphSource_ = nullptr;
  };
}
