#pragma once

#include "dicts/corpus_base.hpp"
#include "dicts/query_cache.hpp"
#include "dict_search.hpp"
#include "search_request.hpp"
#include <iterator>

namespace Search
{
class GraphicsSearch
{
  public:
    using Ptr = std::unique_ptr<GraphicsSearch>;
    explicit GraphicsSearch(Nihongo::CorpusBase *corpus) : base_(corpus)
    {
    }

    std::string svg_by_cp(uint32_t id) const;
    std::vector<std::string> radicals_by_cp(uint32_t id) const;

    /// One kanji's stroke paths in writing order (#194). Empty when the
    /// codepoint is not in KanjiVG. Feed to Nihongo::buildKanjiStrokes.
    Search::KanjiStrokePaths stroke_paths_by_cp(uint32_t cp) const;

    /// The kanji's KanjiVG component elements (#350) — the parts, with one
    /// instance of the self-element removed (語 is not a part of 語).
    /// Duplicates are meaningful (品 lists 口 three times); empty when the
    /// codepoint is not decomposed. This is what radicals_by_cp was meant to
    /// be; that stub discards its rows and stays untouched for #298 to
    /// settle.
    std::vector<std::string> components_by_cp(uint32_t cp) const;

    /// The IMMEDIATE positioned constituents (#352): 買 → 罒+貝, not 貝's
    /// own 目+八 as well. The flat KanjiVG_group table carries positions at
    /// every depth of the tree and stores no parent links, so the top level
    /// is recovered by subtraction: one instance of every element found
    /// inside a listed part is removed as that part's internals.
    std::vector<Search::KanjiPlacedComponent> placed_components_by_cp(uint32_t cp) const;

    /// The Cut answer key (Jukugo D17): EVERY radical-marked group as its
    /// own acceptable answer — element, kind, and the strokes under it —
    /// ranked general > tradit > nelson, so [0] is the one to teach.
    /// 学 → {子/general/{5,6,7}}; 去 → {厶/tradit/{3,4}, 土/nelson/{0,1,2}}.
    /// One flat set once unioned 去's five strokes into a quiz nobody
    /// could win (a field .jkg log caught it) — answers stay separate.
    /// Only single-codepoint kanji-range elements qualify: the named
    /// radical becomes a CARD, and a ⺍-style glyph cannot chain.
    /// Sources, in order: the KanjiVG_stroke_group table the game-corpus
    /// builder ships, else the raw SVG when this corpus still carries it
    /// (the full corpus does). Empty when neither knows — Cut is simply
    /// not offered then.
    std::vector<Search::KanjiRadicalAnswer> radical_stroke_answers_by_cp(uint32_t cp) const;
    std::vector<uint32_t> search(SearchRequest::Ptr request) const;

  private:
    Nihongo::CorpusBase *base_;

    /// Prepared statements, reused across calls. mutable because the query
    /// methods are const: a cache is not part of the observable state.
    /// Preparing a statement dominated these queries - see PERF-ANALYSIS.md.
    mutable Nihongo::PreparedStatementCache stmtCache_;
};
} // namespace Search

namespace GraphicsSearchStrategies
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
} // namespace GraphicsSearchStrategies