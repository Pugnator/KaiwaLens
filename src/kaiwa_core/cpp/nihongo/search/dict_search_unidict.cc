#include <locale>
#include <codecvt>
#include <regex>
#include <iostream>

#include "nihongo/unidic_search.hh"

#include "dict_search.hh"
#include "kana_proc.hh"
#include "nihongo/nihongo.hh"
#include "nihongo/unicode_convert.hh"

#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <SQLiteCpp/SQLiteCpp.h>

namespace Search
{
DictSearch::UNIDICT::UNIDICT(Nihongo::CorpusBase *base)
{
    RECORD_CALL();
    unidict_ = std::make_unique<UniDicSearch>(base);
}

bool DictSearch::UNIDICT::available()
{
    RECORD_CALL();
    return unidict_ && unidict_->available();
}

DictSearch::UNIDICT::~UNIDICT()
{
    RECORD_CALL();
}

// Lookup methods
std::vector<uint32_t> DictSearch::UNIDICT::lookup(const std::string &word)
{
    RECORD_CALL();
    return unidict_->lookup(word);
}

std::vector<uint32_t> DictSearch::UNIDICT::id_by_surface(const std::string &word)
{
    RECORD_CALL();
    return unidict_->id_by_surface(word);
}

std::vector<uint32_t> DictSearch::UNIDICT::id_by_lemma(const std::string &lemma)
{
    RECORD_CALL();
    return unidict_->id_by_lemma(lemma);
}

// Data accessors
std::string DictSearch::UNIDICT::surface_by_id(uint32_t id)
{
    RECORD_CALL();
    return unidict_->surface_by_id(id);
}

std::string DictSearch::UNIDICT::lemma_by_id(uint32_t id)
{
    RECORD_CALL();
    return unidict_->lemma_by_id(id);
}

std::string DictSearch::UNIDICT::lemma_reading_by_id(uint32_t id)
{
    RECORD_CALL();
    return unidict_->lemma_reading_by_id(id);
}

std::string DictSearch::UNIDICT::pos1_by_id(uint32_t id)
{
    RECORD_CALL();
    return unidict_->pos1_by_id(id);
}

std::string DictSearch::UNIDICT::pos2_by_id(uint32_t id)
{
    RECORD_CALL();
    return unidict_->pos2_by_id(id);
}

std::string DictSearch::UNIDICT::conjugation_type_by_id(uint32_t id)
{
    RECORD_CALL();
    return unidict_->conjugation_type_by_id(id);
}

std::string DictSearch::UNIDICT::conjugation_form_by_id(uint32_t id)
{
    RECORD_CALL();
    return unidict_->conjugation_form_by_id(id);
}

// Convenience methods
UniDicEntry DictSearch::UNIDICT::get_entry(uint32_t id)
{
    RECORD_CALL();
    return unidict_->get_entry(id);
}

UniDicEntry DictSearch::UNIDICT::lookup_first(const std::string &word)
{
    RECORD_CALL();
    return unidict_->lookup_first(word);
}

std::string DictSearch::UNIDICT::accent_type_by_surface(const std::string &word, const std::string &reading)
{
    RECORD_CALL();
    return unidict_->accent_type_by_surface(word, reading);
}

std::vector<UniDicMorpheme> DictSearch::UNIDICT::common_prefix_morphemes(const std::string &text)
{
    RECORD_CALL();
    return unidict_->common_prefix_morphemes(text);
}

std::vector<std::pair<std::size_t, std::int32_t>> DictSearch::UNIDICT::common_prefix_costs(const std::string &text)
{
    RECORD_CALL();
    return unidict_->common_prefix_costs(text);
}

bool DictSearch::UNIDICT::has_joins()
{
    RECORD_CALL();
    return unidict_->has_joins();
}

std::int32_t DictSearch::UNIDICT::join_cost(std::int32_t right, std::int32_t left) const
{
    return unidict_->join_cost(right, left);
}

std::shared_ptr<const std::vector<DictManagement::UnknownWords::Row>> DictSearch::UNIDICT::unknown_rows()
{
    RECORD_CALL();
    return unidict_->unknown_rows();
}

std::vector<UniDicPrefixRow> DictSearch::UNIDICT::common_prefix_rows(const std::string &text)
{
    RECORD_CALL();
    return unidict_->common_prefix_rows(text);
}

// Asked at every position of a lattice: the search it forwards to is timed.
void DictSearch::UNIDICT::append_prefix_rows(std::string_view text, std::vector<UniDicPrefixRow> &out)
{
    unidict_->append_prefix_rows(text, out);
}

std::optional<UniDicMorpheme> DictSearch::UNIDICT::morpheme_by_contexts(const std::string &surface,
                                                                        std::int32_t left_id, std::int32_t right_id)
{
    RECORD_CALL();
    return unidict_->morpheme_by_contexts(surface, left_id, right_id);
}

std::optional<UniDicMorpheme> DictSearch::UNIDICT::min_cost_morpheme(const std::string &surface)
{
    RECORD_CALL();
    return unidict_->min_cost_morpheme(surface);
}

std::optional<int32_t> DictSearch::UNIDICT::surface_cost(const std::string &surface)
{
    RECORD_CALL();
    return unidict_->surface_cost(surface);
}

std::vector<UniDicMorpheme> DictSearch::UNIDICT::lemma_costs(const std::string &surface)
{
    RECORD_CALL();
    return unidict_->lemma_costs(surface);
}
} // namespace Search
