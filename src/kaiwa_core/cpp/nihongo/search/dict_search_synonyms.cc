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
#include "nihongo/synonyms_search.hh"

#include "logger/log.hpp"
#include "metrics/profiler.hh"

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
} // namespace Search