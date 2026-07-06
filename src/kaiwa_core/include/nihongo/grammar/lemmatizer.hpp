/**
 * @file lemmatizer.hpp
 * @brief UniDic-primary Japanese lemmatizer (surface → dictionary form).
 *
 * The algorithm depends only on an injected @ref Grammar::IUniDicSource, which
 * makes @ref Grammar::Lemmatizer fully unit-testable with an in-test mock — no
 * database required. The real adapter wraps @ref Search::DictSearch::UNIDICT.
 *
 * Design:
 *  1. UniDic surface → lemma (direct, no rule guessing) for inflected words.
 *  2. Text segmentation via longest UniDic surface prefix (for verb chains).
 *  3. Rule-based Grammar::Stemmer is *not* included here — it is the caller's
 *     OOV fallback.
 *
 * @see specs/015-unidic-full-support/plan.md
 */

#pragma once

#include "kaiwa_api.hpp"
#include "nihongo/unidic_search.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Grammar
{
  /// Lemmatization result for one surface form / morpheme.
  struct LemmaResult
  {
    std::string surface;           ///< The matched surface (may be a morpheme prefix of input).
    std::string lemma;             ///< 語彙素 — dictionary/citation form.
    std::string reading;           ///< lemma_reading in katakana.
    std::string pos;               ///< pos1 e.g. "動詞", "形容詞", "名詞", …
    std::string conjugation_type;  ///< 活用型 e.g. "五段-カ行", "一段", "サ変".
    std::string conjugation_form;  ///< 活用形 e.g. "連用形", "終止形".
    bool found = false;            ///< false when UniDic had no entry for the surface.
    bool via_fallback = false;     ///< true when the lemma was produced by the rule-based OOV fallback.
  };

  /**
   * @brief One UniDic morpheme candidate starting at a lattice position.
   *
   * Lightweight value used to build the segmentation lattice. Carries the UniDic
   * word emission @ref cost so @ref Lemmatizer::analyze can pick the minimum-cost
   * path instead of a naive longest match.
   */
  struct MorphCandidate
  {
    std::string surface;           ///< Surface form (a codepoint-prefix of the remaining text).
    std::string lemma;             ///< 語彙素 — dictionary/citation form.
    std::string reading;           ///< lemma_reading in katakana.
    std::string pos;               ///< pos1.
    std::string conjugation_type;  ///< 活用型.
    std::string conjugation_form;  ///< 活用形.
    std::int32_t cost = 0;         ///< UniDic word emission cost (lower = more likely).
  };

  /**
   * @brief Abstract source of UniDic morphological data.
   *
   * Header-only pure abstract (inline destructor) so mocks can derive without
   * an exported symbol.
   */
  class IUniDicSource
  {
  public:
    virtual ~IUniDicSource() = default;

    /// Look up a surface form and return its morphological entry.
    virtual Search::UniDicEntry lookup(std::string_view surface) const = 0;

    /**
     * @brief Longest UniDic surface prefix of @p text (codepoint-accurate).
     * @return The matching prefix, or an empty string when nothing matches.
     */
    virtual std::string longestPrefix(std::string_view text) const = 0;

    /**
     * @brief All UniDic morphemes whose surface is a codepoint-prefix of @p text.
     *
     * Each returned candidate carries its word emission @ref MorphCandidate::cost.
     * When multiple dictionary rows share a surface, the lowest-cost row is
     * returned for that surface. Used to build the segmentation lattice.
     * @return Candidates (any order); empty when nothing matches.
     */
    virtual std::vector<MorphCandidate> commonPrefixes(std::string_view text) const = 0;
  };

  /**
   * @brief UniDic-primary lemmatizer.
   *
   * Holds a reference to an @ref IUniDicSource for the lifetime of the lemmatizer.
   */
  class KAIWA_API Lemmatizer
  {
  public:
    /// Callback type for out-of-vocabulary fallback (e.g. wrapping Grammar::Stemmer).
    /// Receives the surface; should return the best-guess dictionary form, or an empty
    /// string when it cannot produce one.
    using OovFallback = std::function<std::string(std::string_view surface)>;

    explicit Lemmatizer(const IUniDicSource &source, OovFallback fallback = nullptr);

    /**
     * @brief Lemmatize a single surface form or morpheme.
     *
     * If UniDic has an entry, returns its lemma + morphological fields.
     * If not found, returns a result with @c found=false and lemma==surface.
     */
    LemmaResult lemmatize(std::string_view surface) const;

    /**
     * @brief Segment @p text into morphemes and lemmatize each.
     *
     * Builds a lattice of UniDic morpheme candidates and selects the
     * minimum total word-cost path (unigram cost model). This avoids the
     * naive longest-match failure where 勉強しています mis-segments into
     * 勉強／して(そして)／います(坐す); the min-cost path yields
     * 勉強／し(する)／て／い(いる)／ます. Unknown spans fall back to a
     * single codepoint routed through @ref lemmatize.
     */
    std::vector<LemmaResult> analyze(std::string_view text) const;

  private:
    const IUniDicSource &source_;
    OovFallback fallback_;
  };
}
