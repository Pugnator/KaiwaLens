/**
 * @file stemmer_base.hh
 * @brief Base class for Japanese word stemming
 *
 * Provides morphological analysis to extract plain/dictionary forms from
 * conjugated Japanese words. Uses PIMPL to hide Lua scripting dependencies.
 */

#pragma once
#include <memory>
#include <string>
#include <vector>

#include "kaiwa_api.hh"

namespace Grammar
{
/**
 * @brief Result pairing a base form with its matched conjugation patterns
 */
struct StemMatch
{
    std::string base;                 ///< Candidate base/dictionary form
    std::vector<std::string> matches; ///< Conjugation patterns that matched
    /// Rule-chain records only (chainDetails): the applied groups' stable
    /// ids in strip order, and the grammar the chain carries as the rule
    /// table states it - "past", "negative", "polite", or the default
    /// ("present", "positive", "plain"). Empty on the per-class records.
    std::vector<std::string> ids;
    std::string tense;
    std::string polarity;
    std::string formality;
};

/// One rule chain of a word, as Stemmer.explainChains reports it.
struct ExplainedChain
{
    std::string base;                 ///< the dictionary form the chain reaches
    std::vector<std::string> ids;     ///< the rules applied, in strip order
    std::vector<std::string> classes; ///< the classes it may validate as
    std::string validatedAs;          ///< the class the dictionary confirms; empty when none does
    std::string tense;
    std::string polarity;
    std::string formality;
    std::string voice; ///< empty when the chain carries none
};

/// What the engine makes of a word, as data (Stemmer.explainChains): what
/// explain() says for a person.
struct Explanation
{
    std::string best;                   ///< the best plain form; empty when none
    bool deinflector = false;           ///< the rule table is loaded
    std::vector<ExplainedChain> chains; ///< the dictionary's answers first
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
class KAIWA_API BaseStemmer
{
  public:
    using Ptr = std::unique_ptr<BaseStemmer>;

  protected:
    /** @brief Construct with a Japanese word to stem */
    explicit BaseStemmer(std::string word);
    BaseStemmer(const BaseStemmer &) = delete;
    BaseStemmer &operator=(const BaseStemmer &) = delete;

  public:
    virtual ~BaseStemmer();

    BaseStemmer(BaseStemmer &&) noexcept;
    BaseStemmer &operator=(BaseStemmer &&) noexcept;

    /** @brief Set a new word for analysis */
    BaseStemmer &word(const std::string &word);
    /** @brief Get the current word being analyzed */
    const std::string &word() const;

    /** @brief Return the best-guess dictionary form */
    std::string String() const;
    /** @brief Return the bare stem (without verb class suffix) */
    std::string bareStem() const;
    /** @brief Return the terminal/conclusive form */
    std::string terminalForm() const;
    /** @brief Return all detected stem candidates */
    std::vector<std::string> stems() const;
    /** @brief Return possible parts of speech for this word */
    std::vector<std::string> possiblePos() const;
    /** @brief Return candidate dictionary forms assuming ichidan verb */
    std::vector<std::string> ichidanPlainForms() const;
    /** @brief Return candidate dictionary forms assuming godan verb */
    std::vector<std::string> godanPlainForms() const;
    /** @brief Return candidate dictionary forms for irregular verbs */
    std::vector<std::string> irregularPlainForms() const;
    /** @brief Return all candidate dictionary forms (union of all classes) */
    std::vector<std::string> allPlainForms() const;
    /** @brief Return ichidan stem details with match info */
    std::vector<StemMatch> ichidanDetails() const;
    /** @brief Return godan stem details with match info */
    std::vector<StemMatch> godanDetails() const;
    /** @brief Return irregular verb stem details with match info */
    std::vector<StemMatch> irregularDetails() const;
    /**
     * @brief Rule-chain deinflection results (issue #286).
     *
     * Each entry pairs a candidate base with the applied transform names in
     * strip order (e.g. 向いています → base 向く, matches
     * {"～ます (polite)", "～ている (progressive)", "～て (te-form)"}).
     * Covers auxiliary stacks the per-class catalogs cannot enumerate.
     */
    std::vector<StemMatch> chainDetails() const;
    /** @brief Return the single best candidate dictionary form */
    std::string bestPlainForm() const;
    /// When the word is a headword as written AND an inflection the books
    /// name (読める, 打たれる, すんな), the verb or adjective it is an
    /// inflection of; empty otherwise. Lua decides (Stemmer.bookLemma,
    /// spec 030 T045); the analyzer and the card lead with it.
    std::string bookLemma() const;
    /// Whether the word is a passive or causative form by the rule table
    /// (Stemmer.isVoiceForm): where it is also a headword, the analyzer
    /// names the inflection (食べられる: 食べる, passive).
    bool isVoiceForm() const;
    /// Whether する is worth offering as @p word's dictionary form
    /// (Stemmer.mayBeSuru).
    static bool mayBeSuru(const std::string &word);
    /// する when @p word is a form of する itself or @p lemma is する in any
    /// spelling; empty otherwise (Stemmer.suruLemma).
    static std::string suruLemma(const std::string &word, const std::string &lemma);
    /// The dictionary's spelling of a UniDic lemma (Stemmer.dictionarySpelling).
    static std::string dictionarySpelling(const std::string &lemma);
    /// The part of speech of a compound the dictionary lacks, which the
    /// analyser reads in its parts (闘い抜く, 追加編制する); empty when
    /// @p candidate is no such compound (Stemmer.compoundPos).
    static std::string compoundPos(const std::string &candidate);
    /**
     * @brief What the engine makes of the word, as text for a person: the
     * best plain form, then every rule chain with its ids, the classes it
     * may validate as, and whether the dictionary validates it
     * (`kaiwa_cli --explain`).
     */
    std::string explain() const;
    /// The same, as data, for kaiwa_cli explain (spec 038).
    Explanation explainChains() const;

    /**
     * @brief The stem when the word can be an inflected form, else empty:
     * a word whose last codepoint is not hiragana (bare kanji, katakana) is
     * not conjugated. The policy lives in Lua (`Stemmer.stemIfInflected`);
     * this only transports it (spec 030, Phase 8).
     */
    std::string stemIfInflected() const;
    /// The same answer for @p text, without stemming it first: what the
    /// analyser asks of a surface it lacks, most of which are not
    /// inflected at all (Stemmer.stemIfInflected).
    static std::string stemIfInflected(const std::string &text);

    /**
     * @brief One inflector method and the grammar of the form it makes, as
     * `inflection/forms.lua` records it: the tense, polarity and formality,
     * and the label the interface shows.
     */
    struct InflectionForm
    {
        std::string method;
        std::string tense;
        std::string polarity;
        std::string formality;
        std::string label;
        bool dictionary = false; ///< the dictionary form itself
    };

    /**
     * @brief Every entry of `inflection/forms.lua`, read through
     * `Stemmer.inflectionForms()`. C++ keeps no table of its own (spec 030,
     * Phase 8; before, WordAnalyzer mirrored the Lua inventory by hand).
     */
    static std::vector<InflectionForm> inflectionForms();

  private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Yomitan-style scan lookup (issue #286): the word @p utf8 starts
 * with - the longest prefix that is a dictionary word or deinflects to one
 * via the rule chains, unless it ends inside a UniDic morpheme and a
 * shorter one does not (`Stemmer.scanPrefix`). Empty when nothing
 * validates. Same threading contract as the stemmer (UI/grammar/Lua call
 * chain).
 */
KAIWA_API std::string scanLookupPrefix(const std::string &utf8);

/// One word of a line as the overlay shows it: `known` when the scan
/// chose it, false for text no word takes and for what is not Japanese.
struct ScanWord
{
    std::string text;
    bool known = false;
    /// On a known word, the JMdict headword that validated it: the word
    /// itself, or what it deinflects to (食べたら → 食べる, 勉強しています →
    /// 勉強). Empty otherwise.
    std::string base;
};

/**
 * @brief @p utf8 as the overlay's words, each the word scanLookupPrefix
 * would choose at its position (`Stemmer.segment`): what is shown and what
 * a click looks up agree. Empty when the scan could not run.
 */
KAIWA_API std::vector<ScanWord> scanSegments(const std::string &utf8);
} // namespace Grammar
