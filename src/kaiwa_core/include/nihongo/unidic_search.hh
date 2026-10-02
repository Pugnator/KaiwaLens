#pragma once

#include <chrono>
#include "dicts/corpus_base.hh"
#include "dicts/query_cache.hh"
#include "dicts/unidic_unknown.hh"
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace DictManagement::WordJoins
{
struct Tables;
}

namespace Search
{
/**
 * @brief Lightweight result structure for UniDic lookups
 *
 * Represents a single entry from the UniDic dictionary with all relevant
 * morphological and lexical information.
 */
struct UniDicEntry
{
    uint32_t id;                  // Database ID
    std::string surface;          // 表層形 (Surface form - word as written)
    std::string lemma;            // 語彙素 (Lexeme - dictionary form)
    std::string lemma_reading;    // 語彙素読み (Lexeme reading in kana)
    std::string pos1;             // 品詞大分類 (Major POS: 動詞, 名詞, etc.)
    std::string pos2;             // 品詞中分類 (Middle POS: 一般, 固有名詞, etc.)
    std::string pos3;             // 品詞小分類 (Small POS classification)
    std::string pos4;             // 品詞細分類 (Fine POS classification)
    std::string conjugation_type; // 活用型 (Conjugation type: 五段-カ行, etc.)
    std::string conjugation_form; // 活用形 (Conjugation form: 終止形, etc.)
    bool found;                   // Indicates if entry exists
};

/**
 * @brief Lightweight morpheme candidate for lattice segmentation.
 *
 * Carries the UniDic word emission @ref cost so callers can build a
 * minimum-cost segmentation lattice. Returned by
 * @ref UniDicSearch::common_prefix_morphemes.
 */
struct UniDicMorpheme
{
    std::string surface;          // 表層形
    std::string lemma;            // 語彙素
    std::string lemma_reading;    // 語彙素読み
    std::string pos1;             // 品詞大分類
    std::string conjugation_type; // 活用型
    std::string conjugation_form; // 活用形
    int32_t cost = 0;             // 単語生起コスト (lower = more likely)
    int32_t left_id = 0;          // 左文脈ID: how the word looks to the word before it
    int32_t right_id = 0;         // 右文脈ID: how it looks to the word after it
};

/**
 * @brief One distinct way a surface can sit in a lattice (spec 033): its
 * length, its two UniDic contexts and the lowest cost among its rows with
 * those contexts. What a lattice that weighs how words join chooses by.
 */
struct UniDicPrefixRow
{
    std::size_t codepoints = 0;
    std::int32_t left_id = 0;
    std::int32_t right_id = 0;
    std::int32_t cost = 0;
};

/**
 * @brief Search interface for UniDic dictionary
 *
 * Provides lookup and data retrieval methods for the UniDic morphological
 * dictionary. UniDic contains both dictionary forms and conjugated forms
 * as separate entries, making it ideal for word analysis and validation.
 *
 * Design follows JmdictSearch pattern:
 * - Constructor takes CorpusBase pointer
 * - Lookup methods return vector<uint32_t> (entry IDs)
 * - Accessor methods retrieve data by ID
 * - UniDicEntry struct provides convenient full-entry access
 *
 * Usage example:
 * @code
 *   UniDicSearch search(corpus);
 *   auto entry = search.lookup_first("行く");
 *   if (entry.found) {
 *     std::cout << "POS: " << entry.pos1 << std::endl;        // "動詞"
 *     std::cout << "Lemma: " << entry.lemma << std::endl;     // "行く"
 *     std::cout << "Reading: " << entry.lemma_reading << std::endl; // "イク"
 *   }
 * @endcode
 */
class UniDicSearch
{
  public:
    using Ptr = std::unique_ptr<UniDicSearch>;

    /**
     * @brief Construct a new UniDicSearch object
     * @param corpus Pointer to the corpus database containing UniDic table
     */
    explicit UniDicSearch(Nihongo::CorpusBase *corpus) : base_(corpus)
    {
    }

    // ========================================================================
    // Lookup Methods (return vector of matching entry IDs)
    // ========================================================================

    /**
     * @brief Lookup entries by surface form (word as written)
     * @param word The word to search for (e.g., "行った", "行く")
     * @return Vector of matching entry IDs, empty if not found
     *
     * Searches for exact matches in the 'surface' column.
     * Use for inflected forms or exact word matching.
     */
    std::vector<uint32_t> id_by_surface(const std::string &word);

    /**
     * @brief Lookup entries by lemma (dictionary form)
     * @param lemma The dictionary form to search for (e.g., "行く")
     * @return Vector of matching entry IDs, empty if not found
     *
     * Searches for exact matches in the 'lemma' column.
     * Use when you already know the dictionary form.
     */
    std::vector<uint32_t> id_by_lemma(const std::string &lemma);

    /**
     * @brief Combined lookup by both surface and lemma
     * @param word The word to search for (any form)
     * @return Vector of matching entry IDs, empty if not found
     *
     * Searches both 'surface' and 'lemma' columns (UNION).
     * This is the most flexible lookup - handles both dictionary forms
     * and inflected forms in a single query.
     */
    std::vector<uint32_t> lookup(const std::string &word);

    // ========================================================================
    // Data Accessors (retrieve data by ID)
    // ========================================================================

    /**
     * @brief Get surface form (表層形) by entry ID
     * @param id Entry ID from lookup result
     * @return Surface form string, empty if ID not found
     */
    std::string surface_by_id(uint32_t id);

    /**
     * @brief Get lemma/dictionary form (語彙素) by entry ID
     * @param id Entry ID from lookup result
     * @return Lemma string, empty if ID not found
     */
    std::string lemma_by_id(uint32_t id);

    /**
     * @brief Get lemma reading (語彙素読み) by entry ID
     * @param id Entry ID from lookup result
     * @return Reading in katakana, empty if ID not found
     */
    std::string lemma_reading_by_id(uint32_t id);

    /**
     * @brief Get major POS classification (品詞大分類) by entry ID
     * @param id Entry ID from lookup result
     * @return POS1 string (e.g., "動詞", "名詞", "形容詞"), empty if not found
     *
     * This is the primary POS classification and should be sufficient
     * for most word analysis tasks.
     */
    std::string pos1_by_id(uint32_t id);

    /**
     * @brief Get middle POS classification (品詞中分類) by entry ID
     * @param id Entry ID from lookup result
     * @return POS2 string (e.g., "一般", "固有名詞"), empty if not found
     */
    std::string pos2_by_id(uint32_t id);

    /**
     * @brief Get small POS classification (品詞小分類) by entry ID
     * @param id Entry ID from lookup result
     * @return POS3 string, empty if not found
     */
    std::string pos3_by_id(uint32_t id);

    /**
     * @brief Get fine POS classification (品詞細分類) by entry ID
     * @param id Entry ID from lookup result
     * @return POS4 string, empty if not found
     */
    std::string pos4_by_id(uint32_t id);

    /**
     * @brief Get conjugation type (活用型) by entry ID
     * @param id Entry ID from lookup result
     * @return Conjugation type (e.g., "五段-カ行", "下一段-バ行"), empty if not found
     *
     * For verbs, this indicates the conjugation class:
     * - "五段-*": Godan verbs (u-verbs)
     * - "上一段-*"/"下一段-*": Ichidan verbs (ru-verbs)
     * - "*変格": Irregular verbs (する, 来る)
     */
    std::string conjugation_type_by_id(uint32_t id);

    /**
     * @brief Get conjugation form (活用形) by entry ID
     * @param id Entry ID from lookup result
     * @return Conjugation form (e.g., "終止形-一般", "連用形-促音便"), empty if not found
     *
     * Indicates the specific inflection:
     * - "終止形": Dictionary form
     * - "連用形": Conjunctive form (te-form, ta-form)
     * - "仮定形": Conditional form
     * - etc.
     */
    std::string conjugation_form_by_id(uint32_t id);

    // ========================================================================
    // Convenience Methods
    // ========================================================================

    /**
     * @brief Get full entry data by ID
     * @param id Entry ID from lookup result
     * @return UniDicEntry struct with all fields populated, found=false if not found
     *
     * Retrieves all morphological data in a single query.
     * More efficient than calling individual accessors multiple times.
     */
    UniDicEntry get_entry(uint32_t id);

    /**
     * @brief Lookup word and return first matching entry
     * @param word The word to search for (any form)
     * @return UniDicEntry struct with all fields, found=false if not found
     *
     * Convenience method that combines lookup() and get_entry().
     * Returns the first match if multiple entries exist.
     *
     * This is the recommended method for simple word lookups.
     */
    UniDicEntry lookup_first(const std::string &word);
    /**
     * @brief UniDic aType for @p word as read @p reading; "" when none.
     *
     * @p reading, when given (hiragana or katakana), restricts the answer to
     * entries with that reading. Without it the answer can belong to a
     * different word that shares the writing: 橋 is also a suffix read キョウ,
     * and the first 橋 row by ID is that suffix - so the card, which shows
     * はし, drew no pitch line for 橋 at all (spec 023, T015). Among matching
     * entries the likeliest wins, by UniDic's own cost, so the common noun
     * 橋 (2) is chosen over the surname 橋 (1). `*` is UniDic's "no data"
     * and is never an answer.
     *
     * "" also on a pre-#341 schema without the column (#342), so callers
     * need no schema awareness.
     */
    std::string accent_type_by_surface(const std::string &word, const std::string &reading = {});

    /**
     * @brief All morphemes whose surface is a codepoint-prefix of @p text.
     *
     * For each distinct prefix surface present in UniDic, returns the
     * lowest-cost row (via MIN over the emission cost). Used to build a
     * segmentation lattice. Prefix lengths are bounded to a sane maximum.
     * @param text UTF-8 text; prefixes are taken by codepoint.
     * @return Candidate morphemes (unordered), empty if none match.
     */
    std::vector<UniDicMorpheme> common_prefix_morphemes(const std::string &text);

    /**
     * @brief The lowest cost of every UniDic surface that is a codepoint
     * prefix of @p text, as (length in codepoints, cost): what a
     * segmentation lattice needs to choose its path, without the rows.
     *
     * Answered from an in-memory index of every surface's lowest cost, built
     * once per corpus file on first use (half a second; about 15 MB). The
     * lattice asked common_prefix_morphemes at every position, and SQLite
     * spent 48 us there gathering every row of every surface to take the
     * minimum (2026-10-01). Same costs, same bound on the prefix length.
     * Falls back to common_prefix_morphemes when the index cannot be built.
     */
    std::vector<std::pair<std::size_t, std::int32_t>> common_prefix_costs(const std::string &text);

    /**
     * @brief Every distinct (left context, right context) of every UniDic
     * surface that is a codepoint prefix of @p text, at the lowest cost
     * among its rows (spec 033). From the same in-memory index as
     * common_prefix_costs, which holds them (6 bytes a row, 861,866 rows in
     * the 2026-10-02 corpus). Empty when the index cannot be built.
     */
    std::vector<UniDicPrefixRow> common_prefix_rows(const std::string &text);

    /**
     * @brief The row common_prefix_morphemes gives for @p surface: its
     * lowest-cost one, by the same query. For the morphemes a lattice kept.
     */
    std::optional<UniDicMorpheme> min_cost_morpheme(const std::string &surface);

    /**
     * @brief The lowest-cost row of @p surface with these contexts: the row a
     * lattice that weighs joins kept. Empty when there is none.
     */
    std::optional<UniDicMorpheme> morpheme_by_contexts(const std::string &surface, std::int32_t left_id,
                                                       std::int32_t right_id);

    /**
     * @brief Whether this corpus carries UniDic's joining tables (spec 033).
     * Read once per corpus file on first use, checked as the reader corpus
     * checks them (contracts/corpus-joins.md), and logged once.
     */
    bool has_joins();

    /**
     * @brief The cost of a word with right context @p right followed by one
     * with left context @p left; 0 without the tables. Lock-free: the
     * lattice asks it on every step.
     */
    std::int32_t join_cost(std::int32_t right, std::int32_t left) const;

    /**
     * @brief The rows a word the dictionary lacks may take, by its
     * characters' class (UniDicUnknown, spec 034); read once per corpus
     * file and shared. Empty when the corpus has none.
     */
    std::shared_ptr<const std::vector<DictManagement::UnknownWords::Row>> unknown_rows();

    /**
     * @brief Lowest UniDic emission cost for an exact surface (issue #322).
     *
     * The cost is a corpus-frequency proxy: lower means more likely. Exposed
     * so callers choosing between equally-valid analyses can prefer the word
     * people actually use — 行く (2229) over 行う (5524) — instead of falling
     * back on something arbitrary like alphabetical order.
     * @param surface Exact UTF-8 surface, not a prefix.
     * @return The cost, or std::nullopt when the surface is not in UniDic.
     */
    std::optional<int32_t> surface_cost(const std::string &surface);

    /**
     * @brief Every lemma UniDic gives an exact surface, each with its lowest
     * cost (spec 030 T045).
     *
     * 読める has one, 読む: UniDic files it as the potential of 読む. 開ける
     * has 開ける and 開く, and 開ける is the cheaper. The stemmer reads this
     * to decide whether a headword is also an inflection the books name.
     * Only surface, lemma, lemma_reading and cost are filled.
     * @return Empty when the surface is not in UniDic or UniDic is absent.
     */
    std::vector<UniDicMorpheme> lemma_costs(const std::string &surface);

    /**
     * @brief Whether this corpus holds a UniDic table at all.
     *
     * UniDic is optional and often absent, and every method here used to
     * find that out by running its query and catching "no such table" -
     * 655 identical exceptions in one 6,456-line field log (repo review
     * 2026-09-14, R09). The answer is read once from sqlite_master and
     * cached. While absent it is re-read at most every 30 seconds, so an
     * import performed by the running application is noticed without a
     * restart; the log gets one line per change of state, not one per call.
     */
    bool available();

    /// Forget the cached answer so the next call re-probes. For a caller
    /// that knows the corpus changed under it and cannot wait 30 seconds.
    void invalidateAvailability();

    /// The process-wide index behind common_prefix_costs, per corpus file.
    struct SurfaceCosts;

  private:
    /// This corpus file's index, built on first use; null when it cannot be.
    std::shared_ptr<const SurfaceCosts> surfaceIndex();
    /// This corpus file's joining tables, null when it has none; read once
    /// per file and shared, the pointer cached here for join_cost.
    std::atomic<const DictManagement::WordJoins::Tables *> joins_{nullptr};
    std::atomic<bool> joinsKnown_{false};

    Nihongo::CorpusBase *base_; ///< Database connection
    Nihongo::PreparedStatementCache stmtCache_;
    Nihongo::LRUCache<std::string, UniDicEntry> lookupFirstCache_{2048};

    enum class Availability : std::uint8_t
    {
        Unknown,
        Present,
        Absent
    };
    Availability availability_ = Availability::Unknown;
    std::chrono::steady_clock::time_point lastProbe_{};
};
} // namespace Search
