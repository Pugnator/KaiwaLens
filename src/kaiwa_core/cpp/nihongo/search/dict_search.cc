#include <locale>
#include <codecvt>
#include <regex>
#include <iostream>

#include "dict_search.hpp"
#include "kana_proc.hpp"
#include "nihongo/nihongo.hpp"
#include "nihongo/unicode_convert.hpp"

#include "nihongo/jmdict_search.hpp"
#include "nihongo/kanjidict_search.hpp"
#include "nihongo/jlpt_search.hpp"
#include "nihongo/graphics_search.hpp"
#include "nihongo/tatoeba_search.hpp"
#include "nihongo/unidic_search.hpp"

#include "logger/log.hpp"
#include "metrics/profiler.hpp"

#include <SQLiteCpp/SQLiteCpp.h>

namespace Search
{
  DictSearch::DictSearch()
  {
    RECORD_CALL();
    base_ = Nihongo::CorpusBaseFactory::create();
    base_->ensureIndexes();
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
}