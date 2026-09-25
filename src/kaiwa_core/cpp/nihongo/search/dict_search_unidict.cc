#include <locale>
#include <codecvt>
#include <regex>
#include <iostream>

#include "nihongo/unidic_search.hpp"

#include "dict_search.hpp"
#include "kana_proc.hpp"
#include "nihongo/nihongo.hpp"
#include "nihongo/unicode_convert.hpp"

#include "logger/log.hpp"
#include "metrics/profiler.hpp"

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

std::optional<int32_t> DictSearch::UNIDICT::surface_cost(const std::string &surface)
{
    RECORD_CALL();
    return unidict_->surface_cost(surface);
}
} // namespace Search
