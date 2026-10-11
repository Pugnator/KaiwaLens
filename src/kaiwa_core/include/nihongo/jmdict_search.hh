#pragma once

#include <cstdint>
#include <utility>

#include "dicts/corpus_base.hh"
#include "dicts/query_cache.hh"
#include "search_request.hh"
#include "nihongo.hh"
#include "nihongo/antonym_ref.hh"
#include "nihongo/jmdict_sense.hh"
#include "nihongo/sense_tags.hh"
#include <iterator>
#include <unordered_set>
#include <optional>

namespace Search
{
struct JmdictSurfaces;

class JmdictSearch
{
  public:
    using Ptr = std::unique_ptr<JmdictSearch>;
    explicit JmdictSearch(Nihongo::CorpusBase *corpus) : base_(corpus)
    {
    }

    std::vector<uint32_t> search(SearchRequest::Ptr request);
    std::vector<std::string> gloss_by_id(uint32_t id);

    /// The glosses of ONE sense, empty when the corpus has no sense
    /// numbers. A sense may have several glosses, so this is not
    /// gloss_by_id()[senseNo - 1].
    std::vector<std::string> gloss_by_sense(uint32_t id, int32_t senseNo);

    /// True when dictionary.senses.hide covers EVERY sense of this word
    /// that has an English gloss. gloss_by_id deliberately falls back to
    /// the unfiltered list in that case - a dictionary entry must show
    /// something - but a game can just choose another word, and this is
    /// how it knows to.
    bool allSensesHidden(uint32_t id);

    /// Sense numbers hidden by dictionary.senses.hide for this entry.
    /// Empty when the corpus has no sense numbers, which disables the
    /// whole feature rather than guessing at it.
    std::unordered_set<int32_t> hiddenSenses(uint32_t id);

    /// Whether this corpus records sense numbers at all.
    bool corpusHasSenseNumbers();
    std::vector<std::string> read_by_id(uint32_t id);
    std::vector<std::string> misc_by_id(uint32_t id) const;
    std::vector<std::string> sense_info_by_id(uint32_t id) const;
    /// Every sense with its English glosses and notes, in JMdict's order;
    /// one sense holding every gloss on a corpus without sense numbers.
    std::vector<JmdictSense> senses_by_id(uint32_t id);
    /// Whether one of the entry's forms carries a first-tier priority tag
    /// (ichi1, news1, spec1, gai1): the core common vocabulary.
    bool common_by_id(uint32_t id);
    std::vector<std::string> kanji_by_id(uint32_t id);
    uint32_t priority_score_by_id(uint32_t id, const std::string &writtenForm);

    /// Entries the dictionary cross-references from `origId`. Reads the TEXT
    /// xref cell (`word` or `word・N`, newline-joined) and resolves each word
    /// to an entry. Before 2026-09-05 this called getInt() on that column and
    /// returned nothing for all 34,808 values (spec 021, research R3).
    std::vector<uint32_t> cross_refs_by_id(uint32_t origId) const;
    /// Entries sharing `reb` that have a kanji written form (research R1).
    std::vector<uint32_t> homophones_by_reading(const std::string &reb);
    /// Curated antonym references on any sense of `id` (research R2).
    std::vector<AntonymRef> antonyms_by_id(uint32_t id) const;
    std::vector<std::string> misc_list() const;
    std::vector<std::string> dialect_list() const;
    std::vector<std::string> fields_list() const;
    std::vector<std::string> pos_list() const;
    std::vector<std::string> pos_by_id(uint32_t id);
    /// The entry's stored conjugation table, (method, form) in table order
    /// (ConjugatedForms, spec 032 T052); empty without one.
    std::vector<std::pair<std::string, std::string>> conjugated_forms_by_id(uint32_t id);

    std::vector<uint32_t> id_by_kanji(const std::string &word);
    std::vector<uint32_t> id_by_reading(const std::string &word);
    std::vector<uint32_t> id_by_glossary(const std::string &word);
    /// Every distinct surface form (kanji spellings ∪ readings), UTF-8.
    /// One bulk query — used when the corpus is built.
    std::vector<std::string> all_surface_forms();
    /// Every keb and reb with its entries, from the corpus's engine tables
    /// (spec 038): read once per corpus file and shared; null when the
    /// corpus has none, which is refused where the corpus is opened.
    std::shared_ptr<const JmdictSurfaces> surfaceMap();
    std::vector<std::string> priority_tags(const std::string &word) const;
    std::vector<uint32_t> id_by_field(const std::string &field) const;
    std::vector<uint32_t> id_by_pos(const std::string &pos) const;
    std::vector<uint32_t> id_by_misc(const std::string &misc) const;
    std::vector<uint32_t> id_by_dialect(const std::string &dialect) const;

  private:
    Nihongo::CorpusBase *base_;

    // ── Caches ──────────────────────────────────────────────────────
    Nihongo::PreparedStatementCache stmtCache_;
    Nihongo::StringVecCache glossCache_{2048};

    /// Probed lazily: a corpus older than the sense_no columns turns every
    /// sense-aware feature off rather than guessing which sense is which.
    bool senseColumnsChecked_{false};
    bool senseColumnsPresent_{false};

    static const Nihongo::SenseTags::Mask &senseMask();
    Nihongo::StringVecCache readCache_{2048};
    Nihongo::StringVecCache kanjiCache_{2048};
    Nihongo::StringVecCache posCache_{2048};
    Nihongo::IdVecCache idByKanjiCache_{2048};
    Nihongo::IdVecCache idByReadingCache_{2048};
    Nihongo::IdVecCache idByGlossaryCache_{2048};
};
} // namespace Search

namespace JMdictSearchStrategies
{
class ReadingStrategy : public Search::DatabaseSearchStrategy
{
  public:
    using Search::DatabaseSearchStrategy::DatabaseSearchStrategy;

    std::vector<uint32_t> search(const Search::SearchRequest &request) override;
    std::string name() const override
    {
        return "Reading";
    }
};

class KanjiStrategy : public Search::DatabaseSearchStrategy
{
  public:
    using Search::DatabaseSearchStrategy::DatabaseSearchStrategy;

    std::vector<uint32_t> search(const Search::SearchRequest &request) override;
    std::string name() const override
    {
        return "Kanji";
    }
};

class KAIWA_API GlossaryStrategy : public Search::DatabaseSearchStrategy
{
  public:
    using Search::DatabaseSearchStrategy::DatabaseSearchStrategy;

    std::vector<uint32_t> search(const Search::SearchRequest &request) override;
    std::string name() const override
    {
        return "Glossary";
    }
};

class CompositeStrategy : public Search::SearchStrategy
{
    std::vector<std::shared_ptr<Search::SearchStrategy>> strategies;

  public:
    explicit CompositeStrategy(const std::initializer_list<std::shared_ptr<Search::SearchStrategy>> &strategiesList)
        : strategies(strategiesList)
    {
    }

    template <std::input_iterator Iterator> CompositeStrategy(Iterator begin, Iterator end) : strategies(begin, end)
    {
    }

    void addStrategy(const std::shared_ptr<Search::SearchStrategy> &strategy)
    {
        strategies.push_back(strategy);
    }

    std::string name() const override
    {
        return "Composite";
    }

    std::vector<uint32_t> search(const Search::SearchRequest &request) override;
};
} // namespace JMdictSearchStrategies