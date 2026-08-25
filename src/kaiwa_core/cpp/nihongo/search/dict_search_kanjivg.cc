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