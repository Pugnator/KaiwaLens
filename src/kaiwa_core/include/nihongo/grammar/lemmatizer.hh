/**
 * @file lemmatizer.hh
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

#include "kaiwa_api.hh"
#include "nihongo/unidic_entry.hh"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Grammar
{
/// Lemmatization result for one surface form / morpheme.
struct LemmaResult
{
    std::string surface;          ///< The matched surface (may be a morpheme prefix of input).
    std::string lemma;            ///< 語彙素 — dictionary/citation form.
    std::string reading;          ///< lemma_reading in katakana.
    std::string pos;              ///< pos1 e.g. "動詞", "形容詞", "名詞", …
    std::string conjugation_type; ///< 活用型 e.g. "五段-カ行", "一段", "サ変".
    std::string conjugation_form; ///< 活用形 e.g. "連用形", "終止形".
    bool found = false;           ///< false when UniDic had no entry for the surface.
    bool via_fallback = false;    ///< true when the lemma was produced by the rule-based OOV fallback.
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
    std::string surface;          ///< Surface form (a codepoint-prefix of the remaining text).
    std::string lemma;            ///< 語彙素 — dictionary/citation form.
    std::string reading;          ///< lemma_reading in katakana.
    std::string pos;              ///< pos1.
    std::string conjugation_type; ///< 活用型.
    std::string conjugation_form; ///< 活用形.
    std::int32_t cost = 0;        ///< UniDic word emission cost (lower = more likely).
};

/**
 * @brief One way a surface can sit in the lattice (spec 033): its length in
 * codepoints, its UniDic left and right contexts, and its word cost.
 */
struct LatticeRow
{
    std::size_t codepoints = 0;
    std::int32_t left_id = 0;
    std::int32_t right_id = 0;
    std::int32_t cost = 0;
};

/**
 * @brief Which characters are of a kind, for words the dictionary does not
 * have (spec 034): the classes of src/kaiwa_core/lua/analysis/char_classes.lua
 * (UniDic's char.def), as arrays over the BMP. A codepoint above U+FFFF is
 * of the DEFAULT class only.
 */
struct CharClasses
{
    struct Class
    {
        std::string name;
        bool invoke = false; ///< try an unknown word even where a dictionary word starts
        bool group = false;  ///< offer the whole run of the class as one word
        int length = 0;      ///< also offer words of 1..length characters
        bool whole = false;  ///< a run of the class is one word: nothing starts or ends inside it (spec 037)
    };
    std::vector<Class> classes;
    std::uint8_t defaultClass = 0;       ///< the index of DEFAULT in classes
    std::vector<std::uint8_t> classOfCp; ///< 0x10000 entries: each codepoint's class
    std::vector<std::uint32_t> kindsOf;  ///< 0x10000 entries: bit i set when of class i too

    bool empty() const
    {
        return classes.empty();
    }
    std::uint8_t classOf(char32_t c) const
    {
        return c < classOfCp.size() ? classOfCp[c] : defaultClass;
    }
    /// Whether @p c is of class @p cls, as its own class or one it is also of.
    bool isKindOf(char32_t c, std::uint8_t cls) const
    {
        return c < kindsOf.size() ? ((kindsOf[c] >> cls) & 1u) != 0 : cls == defaultClass;
    }
};

/**
 * @brief One way a word the dictionary lacks may sit in the lattice: a row of
 * UniDic's unk.def for its class (the corpus's UniDicUnknown).
 */
struct UnknownRow
{
    std::int32_t left_id = 0;
    std::int32_t right_id = 0;
    std::int32_t cost = 0;
    std::string pos1; ///< the first part-of-speech field (名詞)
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

    /**
     * @brief What commonPrefixes gives, as (length in codepoints, cost) only:
     * all a lattice needs to choose its path. The UniDic source answers it
     * from memory; this default derives it from commonPrefixes.
     */
    virtual std::vector<std::pair<std::size_t, std::int32_t>> commonPrefixCosts(std::string_view text) const
    {
        std::vector<std::pair<std::size_t, std::int32_t>> out;
        for (const MorphCandidate &c : commonPrefixes(text))
        {
            std::size_t codepoints = 0;
            for (const char ch : c.surface)
            {
                codepoints += (static_cast<unsigned char>(ch) & 0xC0) != 0x80 ? 1 : 0;
            }
            out.emplace_back(codepoints, c.cost);
        }
        return out;
    }

    /**
     * @brief The candidate commonPrefixes gives for exactly @p surface; one
     * with an empty surface when there is none. For the morphemes a lattice
     * kept.
     */
    virtual MorphCandidate morpheme(std::string_view surface) const
    {
        for (MorphCandidate &c : commonPrefixes(surface))
        {
            if (c.surface == surface)
            {
                return std::move(c);
            }
        }
        return {};
    }

    /**
     * @brief Whether the corpus carries UniDic's joining costs (spec 033).
     * Without them the lattice chooses by word costs alone, as before.
     */
    virtual bool hasJoins() const
    {
        return false;
    }

    /**
     * @brief Every distinct (length, left context, right context) of every
     * surface prefixing @p text, at its lowest cost. The default has one row
     * per surface, from commonPrefixCosts, with both contexts 0.
     */
    virtual std::vector<LatticeRow> commonPrefixRows(std::string_view text) const
    {
        std::vector<LatticeRow> out;
        for (const auto &[codepoints, cost] : commonPrefixCosts(text))
        {
            out.push_back({codepoints, 0, 0, cost});
        }
        return out;
    }

    /**
     * @brief commonPrefixRows, appended to @p out: what the lattice asks at
     * every position, into a buffer it keeps (spec 038). The default appends
     * commonPrefixRows.
     */
    virtual void appendPrefixRows(std::string_view text, std::vector<LatticeRow> &out) const
    {
        const std::vector<LatticeRow> rows = commonPrefixRows(text);
        out.insert(out.end(), rows.begin(), rows.end());
    }

    /**
     * @brief The cost of a word with right context @p rightId followed by
     * one with left context @p leftId; lower is more likely. 0 without the
     * joining costs.
     */
    virtual std::int32_t joinCost(std::int32_t rightId, std::int32_t leftId) const
    {
        (void)rightId;
        (void)leftId;
        return 0;
    }

    /**
     * @brief The row of @p surface with these contexts, for the morphemes a
     * lattice that weighs joins kept. The default is morpheme(surface).
     */
    virtual MorphCandidate morphemeByContexts(std::string_view surface, std::int32_t leftId, std::int32_t rightId) const
    {
        (void)leftId;
        (void)rightId;
        return morpheme(surface);
    }

    /**
     * @brief The character classes for words the dictionary lacks (spec
     * 034); null without them, and the lattice then falls back to one
     * codepoint at a fixed cost, as before.
     */
    virtual const CharClasses *charClasses() const
    {
        return nullptr;
    }

    /// The rows an unknown word of class @p cls may take; none by default.
    virtual const std::vector<UnknownRow> &unknownRows(std::uint8_t cls) const
    {
        (void)cls;
        static const std::vector<UnknownRow> none;
        return none;
    }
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
     * minimum-cost path. With the corpus's joining costs (spec 033) a step
     * costs its word plus how well it joins the word before it, and the
     * path is kept per right context, as MeCab keeps it; without them, by
     * word costs alone (a unigram model), as before. This avoids the
     * naive longest-match failure where 勉強しています mis-segments into
     * 勉強／して(そして)／います(坐す); the min-cost path yields
     * 勉強／し(する)／て／い(いる)／ます. Unknown spans fall back to a
     * single codepoint routed through @ref lemmatize.
     */
    std::vector<LemmaResult> analyze(std::string_view text) const;

    /// One morpheme of the path analyze() chooses, by its contexts only.
    struct PathStep
    {
        std::string surface;
        std::int32_t left_id = 0;
        std::int32_t right_id = 0;
        bool unknown = false;           ///< the one-codepoint fallback, with no contexts
        std::int32_t unknownClass = -1; ///< a word the dictionary lacks: its class (spec 034)
        std::int32_t unknownRow = -1;   ///< and which of the class's rows it took
    };

    /**
     * @brief The path analyze() chooses, without reading the kept rows: each
     * morpheme's surface and contexts. For counting which contexts a body of
     * text uses (the corpus build, spec 033).
     */
    std::vector<PathStep> analyzeContexts(std::string_view text) const;

    /**
     * @brief analyze() by word costs alone, as it chose before the joining
     * costs (spec 033), whatever the corpus carries. The stemmer asks it
     * when the joined reading of a word on its own is not a reading of a
     * word (stemmer.lua decides when).
     */
    std::vector<LemmaResult> analyzeByWordCosts(std::string_view text) const;

    /// One way to read a text: its morphemes and what the path costs.
    struct Reading
    {
        std::int64_t cost = 0;
        std::vector<LemmaResult> morphemes;
    };

    /**
     * @brief The readings of @p text that cost at most @p margin more than
     * the cheapest, cheapest first (spec 037): analyze()'s path, and for each
     * other dictionary row the first word can take, the cheapest path that
     * opens with it. For a word looked up on its own, where the grammar
     * engine chooses among them (stemmer.lua); analyze() stays the best path.
     */
    std::vector<Reading> readings(std::string_view text, std::int64_t margin) const;

  private:
    /// A dictionary row the first word of a path must take.
    struct FirstWord
    {
        std::size_t codepoints = 0;
        std::int32_t left_id = 0;
        std::int32_t right_id = 0;
    };

    /// The search behind analyze() and analyzeContexts(); @p useJoins false
    /// chooses by word costs alone. With @p first, only paths opening with
    /// that row; @p cost, when given, receives the path's cost.
    std::vector<PathStep> bestPath(std::string_view text, bool useJoins = true, const FirstWord *first = nullptr,
                                   std::int64_t *cost = nullptr) const;
    /// The kept rows of @p path, as analyze() returns them.
    std::vector<LemmaResult> resultsOf(const std::vector<PathStep> &path, bool joins) const;

    const IUniDicSource &source_;
    OovFallback fallback_;
};
} // namespace Grammar
