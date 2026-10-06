/**
 * @file word_analyzer.hh
 * @brief Japanese word grammatical analysis
 *
 * Provides comprehensive grammatical analysis of Japanese words including:
 * - Part of speech identification
 * - Dictionary form extraction
 * - Conjugation detection
 * - Reference conjugation tables for learners
 *
 * @see specs/001-word-info-feature/data-model.md for detailed data structure documentation
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include <optional>

namespace Grammar
{
/**
 * @brief Represents a single conjugation form in a reference table
 *
 * Used to display possible conjugations of a word for educational purposes.
 * For example: "te-form" → "食べて"
 */
struct ConjugationForm
{
    std::string form_label;  ///< Human-readable form name (e.g., "te-form", "polite past")
    std::string conjugation; ///< The conjugated Japanese word (e.g., "食べて")
    /// The generator's method that made it ("pastSimpleForm"): the row's
    /// name in ConjugatedForms (spec 032 T052).
    std::string method;

    /**
     * @brief Construct a conjugation form entry
     * @param label Form name for display
     * @param conj The conjugated word
     */
    ConjugationForm(const std::string &label, const std::string &conj) : form_label(label), conjugation(conj)
    {
    }

    ConjugationForm() = default;
};

/**
 * @brief Encapsulates detected conjugation details for verbs and adjectives
 *
 * Describes the specific conjugation/tense of an input word.
 * For example, "食べた" would have:
 * - tense: "past"
 * - polarity: "positive"
 * - formality: "plain"
 * - form_type: "plain past"
 */
struct ConjugationInfo
{
    std::string tense;     ///< Temporal aspect: "present" or "past"
    std::string polarity;  ///< Affirmation: "positive" or "negative"
    std::string formality; ///< Politeness: "plain" or "polite"
    std::string form_type; ///< Specific grammatical form (e.g., "te-form", "potential")
    /// The form is the dictionary form itself. Set from the Lua tables'
    /// own flag, so nothing compares form_type's wording (AGENTS.md).
    bool dictionary_form = false;
    /// The generator method that makes the form ("pastSimpleNegativeForm"),
    /// when one named it; empty for a form found through a rule chain. What
    /// the card's table highlight prefers when a form appears twice.
    std::string method;

    /**
     * @brief Construct conjugation information
     * @param t Tense ("present" or "past")
     * @param pol Polarity ("positive" or "negative")
     * @param form Formality level ("plain" or "polite")
     * @param ftype Form type description
     */
    ConjugationInfo(const std::string &t, const std::string &pol, const std::string &form, const std::string &ftype)
        : tense(t), polarity(pol), formality(form), form_type(ftype)
    {
    }

    ConjugationInfo() = default;
};

/**
 * @brief Complete grammatical analysis result for a Japanese word
 *
 * Immutable value object returned by WordAnalyzer::analyze().
 * Contains all analysis results including POS, dictionary form,
 * conjugation detection, and reference tables.
 *
 * Example for "食べた":
 * - input: "食べた"
 * - dictionary_form: "食べる"
 * - pos: "Ichidan verb"
 * - conjugation: {tense:"past", polarity:"positive", formality:"plain", form_type:"plain past"}
 * - conjugation_table: [{form_label:"dictionary form", conjugation:"食べる"}, ...]
 */
struct WordAnalysisResult
{
    std::string input;                              ///< Original input word from user
    std::string dictionary_form;                    ///< Base/plain form (may be empty if unknown)
    std::string pos;                                ///< Part of speech classification
    std::optional<ConjugationInfo> conjugation;     ///< Conjugation details (null for nouns/particles)
    std::vector<ConjugationForm> conjugation_table; ///< Reference table of possible conjugations
    /// The JMdict entry conjugation_table is the stored table of
    /// (ConjugatedForms, spec 032 T054); 0 when there is none.
    uint32_t entry_id = 0;
    std::optional<float> confidence; ///< Analysis confidence 0.0-1.0 (for ambiguous words)
    std::string note;                ///< Additional information or warnings

    /**
     * @brief Construct an analysis result
     * @param in Original input word
     * @param dict Dictionary/base form
     * @param p Part of speech
     */
    WordAnalysisResult(const std::string &in, const std::string &dict, const std::string &p)
        : input(in), dictionary_form(dict), pos(p)
    {
    }

    WordAnalysisResult() = default;
};

/**
 * @brief Analyzes Japanese words for grammatical information
 *
 * Uses PIMPL idiom to hide implementation details and dependencies
 * on Stemmer and AnyInflector components.
 *
 * Thread-safe for multiple instances, but individual instances
 * should not be shared across threads.
 *
 * Example usage:
 * @code
 * Grammar::WordAnalyzer analyzer;
 * auto result = analyzer.analyze("食べた");
 *
 * std::cout << "POS: " << result.pos << std::endl;
 * std::cout << "Dictionary form: " << result.dictionary_form << std::endl;
 *
 * if (result.conjugation) {
 *   std::cout << "Tense: " << result.conjugation->tense << std::endl;
 * }
 *
 * for (const auto& form : result.conjugation_table) {
 *   std::cout << form.form_label << ": " << form.conjugation << std::endl;
 * }
 * @endcode
 */
/**
 * @brief Which row of a conjugation table to highlight for @p surface (spec
 * 032 T054, data-model.md "Highlight rule"): the row whose form is the
 * surface; of several, the one @p chainMethod names, else the first.
 * @return the row's index, or -1 when no row is the surface.
 */
KAIWA_API int32_t conjugationHighlight(const std::vector<ConjugationForm> &rows, const std::string &surface,
                                       const std::string &chainMethod);

class KAIWA_API WordAnalyzer
{
  public:
    /**
     * @brief Construct a new Word Analyzer
     */
    WordAnalyzer();

    /**
     * @brief Destructor
     */
    ~WordAnalyzer();

    // Non-copyable (PIMPL idiom)
    WordAnalyzer(const WordAnalyzer &) = delete;
    WordAnalyzer &operator=(const WordAnalyzer &) = delete;

    // Movable
    WordAnalyzer(WordAnalyzer &&) noexcept;
    WordAnalyzer &operator=(WordAnalyzer &&) noexcept;

    /**
     * @brief Analyze a Japanese word for grammatical information
     *
     * Performs comprehensive analysis including:
     * - Part of speech identification (using Stemmer)
     * - Dictionary form extraction
     * - Conjugation detection (for verbs/adjectives)
     * - Reference conjugation table generation
     *
     * @param word Japanese word to analyze (UTF-8)
     * @return WordAnalysisResult Complete analysis results
     *
     * @note Analysis is synchronous and should complete in <200ms per word
     * @note For unknown words, returns result with pos="Unknown" and empty dictionary_form
     */
    WordAnalysisResult analyze(const std::string &word);

    /**
     * @brief Check if an analysis operation is currently in progress
     *
     * @return true if analyze() is currently executing, false otherwise
     *
     * @note This is primarily for GUI integration to show loading indicators.
     *       The current implementation is synchronous, so this always returns false
     *       during the call. Future async implementation may use this.
     */
    bool isAnalyzing() const;

    /**
     * @brief The conjugation table of @p dictionaryForm as a word of class
     * @p pos: what analyze() puts in conjugation_table, without asking the
     * dictionary. Which forms the table shows, their names and their order
     * come from Lua (inflection/conjugation_tables.lua), as every language
     * rule does (AGENTS.md).
     */
    std::vector<ConjugationForm> conjugationTable(const std::string &dictionaryForm, const std::string &pos) const;

    /**
     * @brief The stored conjugation table of JMdict entry @p entryId
     * (ConjugatedForms, spec 032 T054): what analyze() puts in
     * conjugation_table, labelled as conjugationTable() labels its rows.
     * Empty for an entry with no table, and on a corpus without the table:
     * there is no generated fallback (owner, 2026-10-01).
     */
    std::vector<ConjugationForm> storedTable(uint32_t entryId) const;

    /**
     * @brief Which form @p surface is of @p dictionaryForm (class @p pos),
     * found by generating the class's forms and comparing: analyze()'s way
     * when the stemmer's own record names no form. Nothing when none matches.
     */
    std::optional<ConjugationInfo> conjugationByGeneration(const std::string &surface,
                                                           const std::string &dictionaryForm,
                                                           const std::string &pos) const;

  private:
    class Impl;                  ///< Forward declaration for PIMPL
    std::unique_ptr<Impl> pImpl; ///< Pointer to implementation
};

} // namespace Grammar
