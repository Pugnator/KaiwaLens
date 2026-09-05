#pragma once

#include "dicts/corpus_base.hpp"
#include "dicts/query_cache.hpp"
#include "search_request.hpp"
#include "nihongo.hpp"
#include "nihongo/word_similarity.hpp"
#include "nihongo/antonym_ref.hpp"
#include <iterator>
#include <optional>

namespace Search
{
class JmdictSearch
{
  public:
    using Ptr = std::unique_ptr<JmdictSearch>;
    explicit JmdictSearch(Nihongo::CorpusBase *corpus) : base_(corpus) {};

    std::vector<uint32_t> search(SearchRequest::Ptr request);
    std::vector<std::string> gloss_by_id(uint32_t id);
    std::vector<std::string> read_by_id(uint32_t id);
    std::vector<std::string> misc_by_id(uint32_t id) const;
    std::vector<std::string> sense_info_by_id(uint32_t id) const;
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
    /// Coarse kind of word from POS (research R4); empty when no POS row.
    Nihongo::WordKinds kinds_by_id(uint32_t id);
    std::vector<std::string> misc_list() const;
    std::vector<std::string> dialect_list() const;
    std::vector<std::string> fields_list() const;
    std::vector<std::string> pos_list() const;
    std::vector<std::string> pos_by_id(uint32_t id);

    std::vector<uint32_t> id_by_kanji(const std::string &word);
    std::vector<uint32_t> id_by_reading(const std::string &word);
    std::vector<uint32_t> id_by_glossary(const std::string &word);
    /// Every distinct surface form (kanji spellings ∪ readings), UTF-8.
    /// One bulk query — used to build in-memory membership indexes.
    std::vector<std::string> all_surface_forms();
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

class GlossaryStrategy : public Search::DatabaseSearchStrategy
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