#include <locale>
#include <codecvt>
#include <regex>
#include <iostream>

#include "dict_search.hh"
#include "kana_proc.hh"
#include "nihongo/nihongo.hh"
#include "nihongo/unicode_convert.hh"

#include "nihongo/jmdict_search.hh"
#include "nihongo/kanjidict_search.hh"
#include "nihongo/jlpt_search.hh"
#include "nihongo/graphics_search.hh"
#include "nihongo/tatoeba_search.hh"
#include "nihongo/unidic_search.hh"

#include "dicts/engine_tables.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <SQLiteCpp/SQLiteCpp.h>

namespace Search
{
DictSearch::DictSearch()
{
    RECORD_CALL();
    base_ = Nihongo::CorpusBaseFactory::create();
    base_->ensureIndexes();
    // The engine's tables ship inside the corpus (spec 038): a corpus with
    // the dictionaries and without usable tables is refused, by name.
    if (const auto db = base_->getDatabase(); db && DictManagement::EngineTables::needed(*db))
    {
        engineRefusal_ = DictManagement::EngineTables::whyUnusable(*db);
        if (!engineRefusal_.empty())
        {
            LOG_ERROR("Corpus: {}\n", DictManagement::EngineTables::refusalMessage(engineRefusal_));
        }
    }
    jmdict = std::make_unique<JMDICT>(base_.get());
    kanjidict = std::make_unique<KANJIDICT>(base_.get());
    example = std::make_unique<TATOEBA>(base_.get());
    jlpt = std::make_unique<JLPT>(base_.get());
    graph = std::make_unique<KANJI_SVG>(base_.get());
    synonyms = std::make_unique<SYNONYMS>(base_.get());
    unidict = std::make_unique<UNIDICT>(base_.get());
}

DictSearch::~DictSearch()
{
    // Destroy search sub-objects (and their PreparedStatementCache /
    // LRUCache members that hold live SQLite::Statement handles) before
    // the database connection in base_ is closed.
    jmdict.reset();
    kanjidict.reset();
    example.reset();
    jlpt.reset();
    graph.reset();
    synonyms.reset();
    unidict.reset();
}

void DictSearch::preload()
{
    RECORD_CALL();
    if (!base_)
    {
        base_ = Nihongo::CorpusBaseFactory::create();
    }
    base_->preloadCache();
}

DictSearch::Ptr &DictSearch::sharedInstance()
{
    static Ptr instance = std::make_shared<DictSearch>(); // NOSONAR — process-wide by design, see header
    return instance;
}
} // namespace Search