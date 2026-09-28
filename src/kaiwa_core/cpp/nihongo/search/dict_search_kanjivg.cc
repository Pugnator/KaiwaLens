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
DictSearch::KANJI_SVG::KANJI_SVG(Nihongo::CorpusBase *base)
{
    RECORD_CALL();
    graphics_ = std::make_unique<GraphicsSearch>(base);
}

DictSearch::KANJI_SVG::~KANJI_SVG()
{
    RECORD_CALL();
}

Search::KanjiStrokePaths DictSearch::KANJI_SVG::stroke_paths_for_code_point(uint32_t cp) const
{
    return graphics_->stroke_paths_by_cp(cp);
}

std::vector<std::string> DictSearch::KANJI_SVG::components_for_code_point(uint32_t cp) const
{
    return graphics_->components_by_cp(cp);
}

std::vector<Search::KanjiPlacedComponent> DictSearch::KANJI_SVG::placed_components_for_code_point(uint32_t cp) const
{
    return graphics_->placed_components_by_cp(cp);
}

std::vector<Search::KanjiRadicalAnswer> DictSearch::KANJI_SVG::radical_stroke_answers_for_code_point(uint32_t cp) const
{
    return graphics_->radical_stroke_answers_by_cp(cp);
}

std::string DictSearch::KANJI_SVG::vector_graphics_for_code_point(uint32_t id) const
{
    RECORD_CALL();
    return graphics_->svg_by_cp(id);
}

std::vector<std::string> DictSearch::KANJI_SVG::radical_list_by_code_point(uint32_t cp) const
{
    RECORD_CALL();
    return graphics_->radicals_by_cp(cp);
}

std::vector<uint32_t> DictSearch::KANJI_SVG::search(SearchRequest::Ptr request) const
{
    RECORD_CALL();
    return graphics_->search(std::move(request));
}
} // namespace Search