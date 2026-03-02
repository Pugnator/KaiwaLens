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
#include "nihongo/synonyms_search.hpp"

#include "logger/log.hpp"
#include "metrics/profiler.hpp"

#include <SQLiteCpp/SQLiteCpp.h>

namespace Search
{
  DictSearch::SYNONYMS::SYNONYMS(Nihongo::CorpusBase *base)
  {
    RECORD_CALL();
    synonyms_ = std::make_unique<SynonymsSearch>(base);
  }

  DictSearch::SYNONYMS::~SYNONYMS()
  {
    RECORD_CALL();
  }

  std::vector<std::string> DictSearch::SYNONYMS::synonyms_by_word(const std::string &word) const
  {
    RECORD_CALL();
    return synonyms_->synonyms_by_word(word);
  }

  std::vector<std::string> DictSearch::SYNONYMS::all_words() const
  {
    RECORD_CALL();
    return synonyms_->all_words();
  }
}