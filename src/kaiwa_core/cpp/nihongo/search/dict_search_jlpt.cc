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

#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <SQLiteCpp/SQLiteCpp.h>

namespace Search
{
DictSearch::JLPT::JLPT(Nihongo::CorpusBase *base)
{
    RECORD_CALL();
    jlptdict_ = std::make_unique<JlptSearch>(base);
}

DictSearch::JLPT::~JLPT()
{
    RECORD_CALL();
}

std::vector<uint32_t> DictSearch::JLPT::get_words(uint32_t level) const
{
    RECORD_CALL();
    return jlptdict_->get_words(level);
}

std::vector<uint32_t> DictSearch::JLPT::get_voiced_words(uint32_t level) const
{
    RECORD_CALL();
    return jlptdict_->get_voiced_words(level);
}

std::string DictSearch::JLPT::get_word_by_id(uint32_t id) const
{
    RECORD_CALL();
    return jlptdict_->get_word_by_id(id);
}

uint32_t DictSearch::JLPT::level_by_word(const std::string &word) const
{
    return jlptdict_->level_by_word(word);
}

uint32_t DictSearch::JLPT::get_id_by_word(const std::string &word) const
{
    RECORD_CALL();
    return jlptdict_->get_id_by_word(word);
}
} // namespace Search