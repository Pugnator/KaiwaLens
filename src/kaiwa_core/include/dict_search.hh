#pragma once

#include <unordered_set>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <cstddef>
#include <cstdint>
#include "search_request.hh"
#include "kaiwa_api.hh"
#include "nihongo/antonym_ref.hh"
#include "nihongo/jmdict_sense.hh"

namespace Nihongo
{
class CorpusBase;
}

namespace Search
{
class JmdictSearch;
class KanjiDictSearch;
class JlptSearch;
class GraphicsSearch;

/// One kanji's stroke paths in writing order (#194): the SVG `d` data and the
/// KanjiVG stroke-type annotation, parallel vectors. Lives at namespace scope
/// so dict_search.hh can name it with GraphicsSearch only forward-declared.
struct KanjiStrokePaths
{
    std::vector<std::string> d;
    std::vector<std::string> type;
};

/// One positioned constituent of a kanji (#352): the part and the layout
/// slot KanjiVG places it in (left/right/top/bottom/tare/kamae/nyo...).
struct KanjiPlacedComponent
{
    std::string element;
    std::string position;
    /// KanjiVG marks the radical component itself (kvg:radical). The
    /// answer key of the Victory Seal, and free with the split.
    bool radical = false;
};

/// One ACCEPTABLE radical answer for the Cut quiz (Jukugo D17): a
/// radical-marked KanjiVG group, its kind, and the strokes under it.
/// Plural because kanji genuinely carry more than one mark — 去 is 土 by
/// Nelson and 厶 traditionally — and naming either exactly is knowledge.
/// (Unioning them once produced an unwinnable quiz; a field .jkg log
/// caught it.)
struct KanjiRadicalAnswer
{
    std::string element;
    std::string kind;             ///< "general", "tradit", "nelson"
    std::vector<int32_t> strokes; ///< 0-based ordinals, sorted
};
class TatoebaSearch;
class SynonymsSearch;
class UniDicSearch;
struct UniDicEntry;
struct UniDicMorpheme;
struct UniDicPrefixRow;
} // namespace Search

namespace DictManagement::UnknownWords
{
struct Row;
}

namespace Search
{
struct JmdictSurfaces;

/// @brief A main interface for a dictionary search
class KAIWA_API DictSearch
{
  public:
    using Ptr = std::shared_ptr<DictSearch>;

    explicit DictSearch();
    void preload();

    /// Why this engine cannot use the corpus it opened, or empty when it
    /// can (spec 038): a corpus that holds the dictionaries but not usable
    /// engine tables. Said once in the log at open; the command line exits
    /// on it and the application offers the newer corpus.
    const std::string &engineRefusal() const
    {
        return engineRefusal_;
    }

    /**
     * @brief Process-wide shared instance (issue #269).
     *
     * One corpus connection instead of one per consumer (the Lua binding
     * wrappers alone used to hold nine). Returned by reference so a consumer
     * can swap in a fresh instance after a dictionary update and every other
     * consumer picks it up.
     *
     * Threading: DictSearch is NOT internally synchronized (per-subsearch
     * statement and LRU caches). Consumers of the shared instance must run on
     * the same call chain — today that is the UI/grammar/Lua path. Workers
     * that query from their own threads (SnippetProcessor) keep a private
     * instance guarded by their own lock.
     */
    static Ptr &sharedInstance();

    /// @brief JMDIC search methods nested class
    class KAIWA_API JMDICT
    {
      public:
        using Ptr = std::unique_ptr<JMDICT>;

        explicit JMDICT(Nihongo::CorpusBase *base);
        ~JMDICT();
        JMDICT(const JMDICT &) = delete;
        JMDICT &operator=(const JMDICT &) = delete;
        JMDICT(JMDICT &&) = delete;
        JMDICT &operator=(JMDICT &&) = delete;
        // Complicated search methods
        std::vector<uint32_t> search(SearchRequest::Ptr request);

        // Simple search methods
        std::vector<std::string> gloss_by_id(uint32_t id);

        /// Sense-aware companions to gloss_by_id. See nihongo/jmdict_search.hh;
        /// all three are inert on a corpus without sense numbers.
        std::vector<std::string> gloss_by_sense(uint32_t id, int32_t senseNo);
        std::unordered_set<int32_t> hiddenSenses(uint32_t id);
        bool allSensesHidden(uint32_t id);
        bool corpusHasSenseNumbers();
        std::vector<std::string> reading_by_id(uint32_t id);
        /// Coarse frequency ordinal from JMdict's own ke_pri/re_pri tags
        /// (ichi/news/spec/gai tiers + nf buckets); 0 = no priority data.
        /// @p writtenForm scores again when it matches a tagged spelling,
        /// so an entry common AS WRITTEN outranks one common in another
        /// spelling — the homograph ranking signal (#337 follow-up).
        uint32_t priority_score_by_id(uint32_t id, const std::string &writtenForm);
        std::vector<std::string> relevantInfo_by_id(uint32_t id) const;
        std::vector<std::string> sense_info_by_id(uint32_t id) const;
        /// Every sense of the entry with its English glosses and notes, in
        /// JMdict's order, whatever the settings hide; one sense holding every
        /// gloss on a corpus without sense numbers (spec 038, kaiwa_cli lookup).
        std::vector<Search::JmdictSense> senses_by_id(uint32_t id);
        /// One of the entry's forms carries a first-tier priority tag
        /// (ichi1, news1, spec1, gai1): JMdict's core common vocabulary.
        bool common_by_id(uint32_t id);
        std::vector<std::string> kanji_by_id(uint32_t id);
        std::vector<std::string> pos_by_id(uint32_t id);
        /// The entry's stored conjugation table, (method, form) in table
        /// order; empty without one (spec 032 T052).
        std::vector<std::pair<std::string, std::string>> conjugated_forms_by_id(uint32_t id);
        std::vector<uint32_t> cross_refs_by_id(uint32_t origId) const;
        std::vector<uint32_t> homophones_by_reading(const std::string &reb);
        std::vector<Search::AntonymRef> antonyms_by_id(uint32_t id) const;
        std::vector<std::string> all_possible_relevantInfo_values() const;
        std::vector<std::string> all_possible_dialect_values() const;
        std::vector<std::string> all_possible_fieldOfApplication_values() const;
        std::vector<std::string> all_possible_pos_values() const;
        std::vector<uint32_t> id_by_kanji(const std::string &word);
        std::vector<uint32_t> id_by_reading(const std::string &reading);
        std::vector<uint32_t> id_by_glossary(const std::string &glossary);
        /// Every distinct surface form (kanji spellings ∪ readings), UTF-8.
        std::vector<std::string> all_surface_forms();
        /// Every keb and reb with its entries, from the engine tables
        /// (spec 038); null when the corpus has none.
        std::shared_ptr<const JmdictSurfaces> surfaceMap();
        std::vector<std::string> priority_tags(const std::string &word) const;
        std::vector<uint32_t> id_by_fieldOfApplication(const std::string &field) const;
        std::vector<uint32_t> id_by_pos(const std::string &pos) const;
        std::vector<uint32_t> id_by_relevantInfo(const std::string &field) const;
        std::vector<uint32_t> id_by_dialect(const std::string &field) const;

      private:
        std::shared_ptr<JmdictSearch> jmdict_;
    };

    /// @brief KanjiDict search methods nested class
    class KAIWA_API KANJIDICT
    {
      public:
        using Ptr = std::unique_ptr<KANJIDICT>;

        explicit KANJIDICT(Nihongo::CorpusBase *base);
        ~KANJIDICT();
        KANJIDICT(const KANJIDICT &) = delete;
        KANJIDICT &operator=(const KANJIDICT &) = delete;
        KANJIDICT(KANJIDICT &&) = delete;
        KANJIDICT &operator=(KANJIDICT &&) = delete;

        // Complicated search methods
        std::vector<uint32_t> search(SearchRequest::Ptr request);
        std::vector<uint32_t> all_ids() const;
        std::vector<uint32_t> ids_by_grade(uint32_t grade) const;
        std::vector<uint32_t> ids_by_freq(uint32_t freq, uint32_t range = 1) const;
        std::vector<uint32_t> ids_in_string(const std::string &string) const;
        std::vector<uint32_t> ids_by_jlpt(uint32_t level) const;
        std::vector<uint32_t> ids_by_stroke_number(uint32_t strokes) const;

        uint32_t id_by_literal(const char32_t literal) const;
        uint32_t id_by_literal(const std::string &literal) const;
        uint32_t id_by_code_point(const uint32_t ucs) const;
        uint32_t code_point_by_id(const uint32_t id) const;
        uint32_t stroke_number_by_id(uint32_t id) const;
        uint32_t jlpt_by_id(uint32_t id) const;
        uint32_t grade_by_id(uint32_t id) const;
        uint32_t freq_by_id(uint32_t id) const;
        std::string literal_by_id(uint32_t id) const;
        std::vector<std::string> kun_by_id(uint32_t id) const;
        std::vector<std::string> on_by_id(uint32_t id) const;
        std::vector<std::string> meaning_by_id(uint32_t id) const;
        std::vector<std::string> nanori_by_id(uint32_t id) const;

      private:
        std::shared_ptr<KanjiDictSearch> kanjidict_;
    };

    /// @brief JLPT helpers search methods nested class
    class KAIWA_API JLPT
    {
      public:
        using Ptr = std::unique_ptr<JLPT>;

        explicit JLPT(Nihongo::CorpusBase *base);
        ~JLPT();
        JLPT(const JLPT &) = delete;
        JLPT &operator=(const JLPT &) = delete;
        JLPT(JLPT &&) = delete;
        JLPT &operator=(JLPT &&) = delete;

        std::vector<uint32_t> get_words(uint32_t level) const;
        std::vector<uint32_t> get_voiced_words(uint32_t level) const;
        std::string get_word_by_id(uint32_t id) const;
        uint32_t get_id_by_word(const std::string &word) const;
        /// JLPT level of @p word (5 = N5 ... 1 = N1), 0 when unlisted. The
        /// map accessor whose absence made --find-sentences read the table
        /// raw (#351); per-call cost is one indexed lookup.
        uint32_t level_by_word(const std::string &word) const;

      private:
        std::shared_ptr<JlptSearch> jlptdict_;
    };

    /// @brief KanjiVG search methods nested class
    class KAIWA_API KANJI_SVG
    {
      public:
        using Ptr = std::unique_ptr<KANJI_SVG>;

        explicit KANJI_SVG(Nihongo::CorpusBase *base);
        ~KANJI_SVG();
        KANJI_SVG(const KANJI_SVG &) = delete;
        KANJI_SVG &operator=(const KANJI_SVG &) = delete;
        KANJI_SVG(KANJI_SVG &&) = delete;
        KANJI_SVG &operator=(KANJI_SVG &&) = delete;

        std::string vector_graphics_for_code_point(uint32_t id) const;
        /// Ordered stroke paths for one kanji (#194); see
        /// GraphicsSearch::stroke_paths_by_cp.
        KanjiStrokePaths stroke_paths_for_code_point(uint32_t cp) const;
        /// KanjiVG component parts, self-element removed (#350); see
        /// GraphicsSearch::components_by_cp.
        std::vector<std::string> components_for_code_point(uint32_t cp) const;
        /// The IMMEDIATE positioned assembly parts (#352); see
        /// GraphicsSearch::placed_components_by_cp. Empty for kanji whose
        /// top-level split carries no position data (e.g. 食); such kanji
        /// cannot be Forge targets.
        std::vector<KanjiPlacedComponent> placed_components_for_code_point(uint32_t cp) const;
        /// Every acceptable radical answer — element, kind, strokes —
        /// ranked classical first (Jukugo D17's Cut); see
        /// GraphicsSearch::radical_stroke_answers_by_cp.
        std::vector<KanjiRadicalAnswer> radical_stroke_answers_for_code_point(uint32_t cp) const;
        std::vector<std::string> radical_list_by_code_point(uint32_t cp) const;
        std::vector<uint32_t> search(SearchRequest::Ptr request) const;

      private:
        std::shared_ptr<GraphicsSearch> graphics_;
    };

    /// @brief Example search methods nested class
    class KAIWA_API TATOEBA
    {
      public:
        using Ptr = std::unique_ptr<TATOEBA>;

        explicit TATOEBA(Nihongo::CorpusBase *base);
        ~TATOEBA();

        // Complicated search methods
        std::vector<uint32_t> search(SearchRequest::Ptr request) const;
        std::string tatoeba_example(uint32_t id) const;
        /// Random JPN sentence ids that have an English translation (#351).
        std::vector<uint32_t> random_translated_examples(std::size_t count) const;
        /// Random translated JPN sentence ids containing @p text (#353).
        std::vector<uint32_t> examples_containing(const std::string &text, std::size_t limit) const;
        /// Translated JPN sentence ids whose text IS @p sentence, character
        /// for character - never a near miss (spec 022, research R4). A
        /// full-table scan, about 25 ms: call it off the UI thread.
        std::vector<uint32_t> translated_examples_exactly(const std::string &sentence) const;
        std::vector<std::string> tatoeba_translation_eng(uint32_t id) const;
        /// The English translations of sentence @p id, each with its Tatoeba
        /// id (spec 038, kaiwa_cli examples).
        std::vector<std::pair<uint32_t, std::string>> tatoeba_translations_eng(uint32_t id) const;
        std::vector<std::string> tatoeba_translation_rus(uint32_t id) const;
        uint32_t audio_for_example(uint32_t id) const;
        std::string url_for_audio_example(uint32_t id) const;
        std::string author_for_audio_example(uint32_t id) const;
        std::string license_for_audio_example(uint32_t id) const;

        std::vector<uint32_t> examples_for_plain_form(const std::string &plain_form, std::size_t limit = 0) const;
        /// A sentence's words, (plain_form, reading) in sentence order (spec 032 T058).
        std::vector<std::pair<std::string, std::string>> words_of_sentence(uint32_t id) const;
        /// Every sentence with words in TatoebaIndices, in id order.
        std::vector<uint32_t> sentence_ids() const;
        std::vector<uint32_t> voiced_examples_for_plain_form(const std::string &plain_form,
                                                             std::size_t limit = 0) const;
        std::vector<uint32_t> examples_for_reading(const std::string &reading, std::size_t limit = 0) const;
        std::vector<uint32_t> voiced_examples_for_reading(const std::string &reading, std::size_t limit = 0) const;
        std::vector<uint32_t> examples_for_inflected_form(const std::string &actual_form) const;
        std::vector<uint32_t> voiced_examples_for_inflected_form(const std::string &actual_form) const;
        std::vector<uint32_t> examples_by_english_text(const std::string &english_text, std::size_t limit = 0) const;

      private:
        std::unique_ptr<TatoebaSearch> tatoeba_;
    };

    /// @brief Synonyms search methods nested class
    class KAIWA_API SYNONYMS
    {
      public:
        using Ptr = std::unique_ptr<SYNONYMS>;

        explicit SYNONYMS(Nihongo::CorpusBase *base);
        ~SYNONYMS();

        std::vector<std::string> synonyms_by_word(const std::string &word) const;
        std::vector<std::string> all_words() const;

      private:
        std::unique_ptr<SynonymsSearch> synonyms_;
    };

    class KAIWA_API UNIDICT
    {
      public:
        using Ptr = std::unique_ptr<UNIDICT>;

        explicit UNIDICT(Nihongo::CorpusBase *base);
        ~UNIDICT();

        /// Whether UniDic is in the corpus. Memoised: present sticks, absent
        /// is re-probed every 30 s. The card asked DictManagement::isUniDicEmpty
        /// instead, a count query on every build, 0.63 ms of a 2 ms card (#380).
        bool available();
        std::vector<uint32_t> lookup(const std::string &word);
        std::vector<uint32_t> id_by_surface(const std::string &word);
        std::vector<uint32_t> id_by_lemma(const std::string &lemma);

        std::string surface_by_id(uint32_t id);
        std::string lemma_by_id(uint32_t id);
        std::string lemma_reading_by_id(uint32_t id);
        std::string pos1_by_id(uint32_t id);
        std::string pos2_by_id(uint32_t id);
        std::string conjugation_type_by_id(uint32_t id);
        std::string conjugation_form_by_id(uint32_t id);

        Search::UniDicEntry get_entry(uint32_t id);
        Search::UniDicEntry lookup_first(const std::string &word);
        /// aType of @p word as read @p reading (see UniDicSearch); "" when
        /// absent - also on a pre-accent schema (#342).
        std::string accent_type_by_surface(const std::string &word, const std::string &reading = {});
        std::vector<Search::UniDicMorpheme> common_prefix_morphemes(const std::string &text);
        /// (length in codepoints, lowest cost) of each surface prefixing
        /// @p text, from memory: what the lattice chooses its path by.
        std::vector<std::pair<std::size_t, std::int32_t>> common_prefix_costs(const std::string &text);
        /// Each distinct (left context, right context, lowest cost) of each
        /// surface prefixing @p text, from memory (spec 033).
        std::vector<Search::UniDicPrefixRow> common_prefix_rows(const std::string &text);
        /// The same rows, appended to @p out: the lattice's own buffer.
        void append_prefix_rows(std::string_view text, std::vector<Search::UniDicPrefixRow> &out);
        /// The row common_prefix_morphemes gives for @p surface.
        std::optional<Search::UniDicMorpheme> min_cost_morpheme(const std::string &surface);
        /// The lowest-cost row of @p surface with these contexts.
        std::optional<Search::UniDicMorpheme> morpheme_by_contexts(const std::string &surface, std::int32_t left_id,
                                                                   std::int32_t right_id);
        /// Whether the corpus carries the joining tables (spec 033).
        bool has_joins();
        /// The joining cost of right context @p right followed by left
        /// context @p left; 0 without the tables. Lock-free.
        std::int32_t join_cost(std::int32_t right, std::int32_t left) const;
        /// The rows a word the dictionary lacks may take (spec 034).
        std::shared_ptr<const std::vector<DictManagement::UnknownWords::Row>> unknown_rows();
        /// Lowest emission cost for an exact surface — a frequency proxy,
        /// lower being more likely. Empty when UniDic does not know it (#322).
        std::optional<int32_t> surface_cost(const std::string &surface);
        /// Each lemma UniDic gives an exact surface, cheapest first (T045).
        std::vector<Search::UniDicMorpheme> lemma_costs(const std::string &surface);

      private:
        std::unique_ptr<Search::UniDicSearch> unidict_;
    };

    JMDICT::Ptr jmdict;
    KANJIDICT::Ptr kanjidict;
    JLPT::Ptr jlpt;
    KANJI_SVG::Ptr graph;
    TATOEBA::Ptr example;
    SYNONYMS::Ptr synonyms;
    UNIDICT::Ptr unidict;

    /// Must destroy search sub-objects (and their PreparedStatementCache)
    /// before the database connection is closed.
    ~DictSearch();

  private:
    std::shared_ptr<Nihongo::CorpusBase> base_;
    std::string engineRefusal_;

    DictSearch(const DictSearch &) = delete;
    DictSearch &operator=(const DictSearch &) = delete;
    DictSearch(DictSearch &&) = delete;
    DictSearch &operator=(DictSearch &&) = delete;
};
} // namespace Search
