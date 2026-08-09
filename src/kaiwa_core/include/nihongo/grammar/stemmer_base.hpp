/**
 * @file stemmer_base.hpp
 * @brief Base class for Japanese word stemming
 *
 * Provides morphological analysis to extract plain/dictionary forms from
 * conjugated Japanese words. Uses PIMPL to hide Lua scripting dependencies.
 */

#pragma once
#include <memory>
#include <string>
#include <vector>

#include "kaiwa_api.hpp"

namespace Grammar
{
/**
 * @brief Result pairing a base form with its matched conjugation patterns
 */
struct StemMatch
{
    std::string base;                 ///< Candidate base/dictionary form
    std::vector<std::string> matches; ///< Conjugation patterns that matched
};

/**
 * @brief Morphological stemmer for Japanese verbs and adjectives
 *
 * Analyzes a conjugated word to produce candidate dictionary forms
 * grouped by verb class (ichidan, godan, irregular).
 *
 * Thread-safe for multiple instances; individual instances should
 * not be shared across threads.
 */
class BaseStemmer
{
  public:
    using Ptr = std::unique_ptr<BaseStemmer>;

  protected:
    /** @brief Construct with a Japanese word to stem */
    KAIWA_API explicit BaseStemmer(std::string word);
    KAIWA_API BaseStemmer(const BaseStemmer &) = delete;
    KAIWA_API BaseStemmer &operator=(const BaseStemmer &) = delete;

  public:
    KAIWA_API virtual ~BaseStemmer();

    KAIWA_API BaseStemmer(BaseStemmer &&) noexcept;
    KAIWA_API BaseStemmer &operator=(BaseStemmer &&) noexcept;

    /** @brief Set a new word for analysis */
    KAIWA_API BaseStemmer &word(const std::string &word);
    /** @brief Get the current word being analyzed */
    KAIWA_API const std::string &word() const;

    /** @brief Return the best-guess dictionary form */
    KAIWA_API std::string String() const;
    /** @brief Return the bare stem (without verb class suffix) */
    KAIWA_API std::string bareStem() const;
    /** @brief Return the terminal/conclusive form */
    KAIWA_API std::string terminalForm() const;
    /** @brief Return all detected stem candidates */
    KAIWA_API std::vector<std::string> stems() const;
    /** @brief Return possible parts of speech for this word */
    KAIWA_API std::vector<std::string> possiblePos() const;
    /** @brief Return candidate dictionary forms assuming ichidan verb */
    KAIWA_API std::vector<std::string> ichidanPlainForms() const;
    /** @brief Return candidate dictionary forms assuming godan verb */
    KAIWA_API std::vector<std::string> godanPlainForms() const;
    /** @brief Return candidate dictionary forms for irregular verbs */
    KAIWA_API std::vector<std::string> irregularPlainForms() const;
    /** @brief Return all candidate dictionary forms (union of all classes) */
    KAIWA_API std::vector<std::string> allPlainForms() const;
    /** @brief Return ichidan stem details with match info */
    KAIWA_API std::vector<StemMatch> ichidanDetails() const;
    /** @brief Return godan stem details with match info */
    KAIWA_API std::vector<StemMatch> godanDetails() const;
    /** @brief Return irregular verb stem details with match info */
    KAIWA_API std::vector<StemMatch> irregularDetails() const;
    /**
     * @brief Rule-chain deinflection results (issue #286).
     *
     * Each entry pairs a candidate base with the applied transform names in
     * strip order (e.g. 向いています → base 向く, matches
     * {"～ます (polite)", "～ている (progressive)", "～て (te-form)"}).
     * Covers auxiliary stacks the per-class catalogs cannot enumerate.
     */
    KAIWA_API std::vector<StemMatch> chainDetails() const;
    /** @brief Return the single best candidate dictionary form */
    KAIWA_API std::string bestPlainForm() const;

  private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Yomitan-style scan lookup (issue #286): the longest prefix of
 * @p utf8 that is a dictionary word or deinflects to one via the rule
 * chains. Empty when nothing validates. Same threading contract as the
 * stemmer (UI/grammar/Lua call chain).
 */
KAIWA_API std::string scanLookupPrefix(const std::string &utf8);
} // namespace Grammar
