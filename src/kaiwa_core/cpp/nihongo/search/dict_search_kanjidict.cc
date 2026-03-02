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
  DictSearch::KANJIDICT::KANJIDICT(Nihongo::CorpusBase *base)
  {
    RECORD_CALL();
    kanjidict_ = std::make_unique<KanjiDictSearch>(base);
  }

  DictSearch::KANJIDICT::~KANJIDICT()
  {
    RECORD_CALL();
  }

  std::vector<uint32_t> DictSearch::KANJIDICT::all_ids() const
  {
    RECORD_CALL();
    return kanjidict_->id_list();
  }

  uint32_t DictSearch::KANJIDICT::id_by_literal(const char32_t literal) const
  {
    RECORD_CALL();
    return kanjidict_->id_by_literal(literal);
  }

  uint32_t DictSearch::KANJIDICT::id_by_code_point(const uint32_t ucs) const
  {
    RECORD_CALL();
    return kanjidict_->id_by_UCS(ucs);
  }

  uint32_t DictSearch::KANJIDICT::code_point_by_id(const uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->UCS_by_id(id);
  }

  uint32_t DictSearch::KANJIDICT::id_by_literal(const std::string &literal) const
  {
    RECORD_CALL();
    return kanjidict_->id_by_literal(literal);
  }

  uint32_t DictSearch::KANJIDICT::stroke_number_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->strokes_number(id);
  }

  std::vector<uint32_t> DictSearch::KANJIDICT::ids_by_stroke_number(uint32_t strokes) const
  {
    RECORD_CALL();
    return kanjidict_->list_by_stroke_number(strokes);
  }

  uint32_t DictSearch::KANJIDICT::jlpt_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->jlpt(id);
  }

  std::vector<uint32_t> DictSearch::KANJIDICT::ids_by_jlpt(uint32_t jlpt) const
  {
    RECORD_CALL();
    return kanjidict_->list_by_jlpt(jlpt);
  }

  uint32_t DictSearch::KANJIDICT::grade_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->grade(id);
  }

  std::vector<uint32_t> DictSearch::KANJIDICT::ids_by_grade(uint32_t grade) const
  {
    RECORD_CALL();
    return kanjidict_->list_by_grade(grade);
  }

  uint32_t DictSearch::KANJIDICT::freq_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->freq(id);
  }

  std::vector<uint32_t> DictSearch::KANJIDICT::ids_by_freq(uint32_t freq, uint32_t range) const
  {
    RECORD_CALL();
    return kanjidict_->list_by_freq(freq, range);
  }

  std::string DictSearch::KANJIDICT::literal_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->literal(id);
  }

  std::vector<uint32_t> DictSearch::KANJIDICT::ids_in_string(const std::string &source) const
  {
    RECORD_CALL();
    return kanjidict_->id_list_in_string(source);
  }

  std::vector<std::string> DictSearch::KANJIDICT::kun_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->kun(id);
  }

  std::vector<std::string> DictSearch::KANJIDICT::on_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->on(id);
  }

  std::vector<std::string> DictSearch::KANJIDICT::meaning_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->meaning(id);
  }

  std::vector<std::string> DictSearch::KANJIDICT::nanori_by_id(uint32_t id) const
  {
    RECORD_CALL();
    return kanjidict_->nanori(id);
  }
}