#pragma once

#include <utility>

#include "dicts/corpus_base.hh"
#include "dicts/query_cache.hh"
#include "search_request.hh"
#include <cstddef>
#include <iterator>

namespace Search
{
class TatoebaSearch
{
  public:
    using Ptr = std::unique_ptr<TatoebaSearch>;
    explicit TatoebaSearch(Nihongo::CorpusBase *corpus) : base_(corpus)
    {
    }

    std::vector<uint32_t> example_ids_by_reading(const std::string &reading, std::size_t limit = 0) const;
    std::vector<uint32_t> example_ids_by_reading_with_audio(const std::string &reading, std::size_t limit = 0) const;
    std::vector<uint32_t> examples_for_plain_form(const std::string &plain_form, std::size_t limit = 0) const;
    /// A sentence's words as TatoebaIndices lists them, (plain_form, reading)
    /// in sentence order (spec 032 T058).
    std::vector<std::pair<std::string, std::string>> words_of_sentence(uint32_t id) const;
    /// Every sentence TatoebaIndices has words for, in id order.
    std::vector<uint32_t> sentence_ids() const;
    std::vector<uint32_t> voiced_examples_for_plain_form(const std::string &plain_form, std::size_t limit = 0) const;
    std::vector<uint32_t> example_ids_by_inflected_form(const std::string &actual_form) const;
    std::vector<uint32_t> example_ids_by_inflected_form_with_audio(const std::string &inflected) const;
    std::vector<uint32_t> examples_by_english_text(const std::string &english_text, std::size_t limit = 0) const;
    std::vector<uint32_t> random_translated_examples(std::size_t count) const;
    std::vector<uint32_t> examples_containing(const std::string &text, std::size_t limit) const;
    std::vector<uint32_t> translated_examples_exactly(const std::string &sentence) const;
    std::string tatoeba_example(uint32_t id) const;
    std::vector<std::string> tatoeba_translation_eng(uint32_t id) const;
    /// tatoeba_translation_eng with each sentence's Tatoeba id.
    std::vector<std::pair<uint32_t, std::string>> tatoeba_translations_eng(uint32_t id) const;
    std::vector<std::string> tatoeba_translation_rus(uint32_t id) const;
    uint32_t audio_for_example(uint32_t id) const;
    std::string url_for_audio_example(uint32_t id) const;
    std::string author_for_audio_example(uint32_t id) const;
    std::string license_for_audio_example(uint32_t id) const;
    std::vector<uint32_t> search(const SearchRequest::Ptr request) const;

  private:
    Nihongo::CorpusBase *base_;
    mutable Nihongo::PreparedStatementCache stmtCache_;
    mutable Nihongo::IdVecCache plainFormCache_{2048};
    mutable Nihongo::LRUCache<uint32_t, std::string> exampleCache_{2048};
};
} // namespace Search

namespace TatoebaSearchStrategies
{
class KAIWA_API ReadingStrategy : public Search::DatabaseSearchStrategy
{
  public:
    using Search::DatabaseSearchStrategy::DatabaseSearchStrategy;

    std::vector<uint32_t> search(const Search::SearchRequest &request) override;
    std::string name() const override
    {
        return "Reading";
    }
};

class KAIWA_API KanjiStrategy : public Search::DatabaseSearchStrategy
{
  public:
    using Search::DatabaseSearchStrategy::DatabaseSearchStrategy;

    std::vector<uint32_t> search(const Search::SearchRequest &request) override;
    std::string name() const override
    {
        return "Kanji";
    }
};

class TranslationStrategy : public Search::DatabaseSearchStrategy
{
  public:
    using Search::DatabaseSearchStrategy::DatabaseSearchStrategy;

    std::vector<uint32_t> search(const Search::SearchRequest &request) override;
    std::string name() const override
    {
        return "Translation";
    }
};

class InflectionStrategy : public Search::DatabaseSearchStrategy
{
  public:
    using Search::DatabaseSearchStrategy::DatabaseSearchStrategy;

    std::vector<uint32_t> search(const Search::SearchRequest &request) override;
    std::string name() const override
    {
        return "Inflected form";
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
} // namespace TatoebaSearchStrategies