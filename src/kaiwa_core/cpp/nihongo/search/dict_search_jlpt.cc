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

#include "logger/log.hpp"
#include "metrics/profiler.hpp"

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