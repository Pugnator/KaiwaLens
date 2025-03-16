#pragma once

#include "dicts/corpus_base.hpp"

namespace Search
{
  class KanjiSearch
  {
  public:
    using Ptr = std::unique_ptr<KanjiSearch>;
    KanjiSearch(Nihongo::CorpusBase *corpus) : base_(corpus){};

    uint32_t id_by_literal(const char32_t literal);
    uint32_t id_by_UCS(const uint32_t ucs);
    uint32_t UCS_by_id(const uint32_t id);
    uint32_t id_by_literal(const std::string &literal);
    uint32_t freq(uint32_t id);
    uint32_t grade(uint32_t id);
    uint32_t jlpt(uint32_t id);
    uint32_t strokes_number(uint32_t id);

    std::string literal(uint32_t id);

    std::vector<uint32_t> id_list();
    std::vector<uint32_t> list_by_stroke_number(uint32_t strokes);
    std::vector<uint32_t> list_by_jlpt(uint32_t jlpt);
    std::vector<uint32_t> list_by_grade(uint32_t grade);
    std::vector<uint32_t> list_by_freq(uint32_t freq, uint32_t range = 1);
    std::vector<uint32_t> id_list_in_string(const std::string &literal);
    std::vector<std::string> kun(uint32_t id);
    std::vector<std::string> meaning(uint32_t id);
    std::vector<std::string> nanori(uint32_t id);
    std::vector<std::string> on(uint32_t id);

  private:
    Nihongo::CorpusBase *base_;
  };
}