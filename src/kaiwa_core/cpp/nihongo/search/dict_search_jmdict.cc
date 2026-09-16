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
DictSearch::JMDICT::JMDICT(Nihongo::CorpusBase *base)
{
    RECORD_CALL();
    jmdict_ = std::make_unique<JmdictSearch>(base);
}

DictSearch::JMDICT::~JMDICT()
{
    RECORD_CALL();
}

std::vector<uint32_t> DictSearch::JMDICT::search(SearchRequest::Ptr request)
{
    RECORD_CALL();
    return jmdict_->search(std::move(request));
}

std::vector<uint32_t> DictSearch::JMDICT::id_by_kanji(const std::string &word)
{
    RECORD_CALL();
    return jmdict_->id_by_kanji(word);
}

std::vector<uint32_t> DictSearch::JMDICT::id_by_reading(const std::string &word)
{
    RECORD_CALL();
    return jmdict_->id_by_reading(word);
}

std::vector<uint32_t> DictSearch::JMDICT::id_by_glossary(const std::string &word)
{
    RECORD_CALL();
    return jmdict_->id_by_glossary(word);
}

std::vector<std::string> DictSearch::JMDICT::all_surface_forms()
{
    RECORD_CALL();
    return jmdict_->all_surface_forms();
}

std::vector<std::string> DictSearch::JMDICT::priority_tags(const std::string &word) const
{
    RECORD_CALL();
    return jmdict_->priority_tags(word);
}

std::vector<std::string> DictSearch::JMDICT::gloss_by_id(uint32_t id)
{
    RECORD_CALL();
    return jmdict_->gloss_by_id(id);
}

std::vector<std::string> DictSearch::JMDICT::gloss_by_sense(uint32_t id, int senseNo)
{
    RECORD_CALL();
    return jmdict_->gloss_by_sense(id, senseNo);
}

std::unordered_set<int> DictSearch::JMDICT::hiddenSenses(uint32_t id)
{
    RECORD_CALL();
    return jmdict_->hiddenSenses(id);
}

bool DictSearch::JMDICT::allSensesHidden(uint32_t id)
{
    RECORD_CALL();
    return jmdict_->allSensesHidden(id);
}

bool DictSearch::JMDICT::corpusHasSenseNumbers()
{
    RECORD_CALL();
    return jmdict_->corpusHasSenseNumbers();
}

std::vector<std::string> DictSearch::JMDICT::reading_by_id(uint32_t id)
{
    RECORD_CALL();
    return jmdict_->read_by_id(id);
}

uint32_t DictSearch::JMDICT::priority_score_by_id(uint32_t id, const std::string &writtenForm)
{
    RECORD_CALL();
    return jmdict_->priority_score_by_id(id, writtenForm);
}

std::vector<std::string> DictSearch::JMDICT::relevantInfo_by_id(uint32_t id) const
{
    RECORD_CALL();
    return jmdict_->misc_by_id(id);
}

std::vector<std::string> DictSearch::JMDICT::sense_info_by_id(uint32_t id) const
{
    RECORD_CALL();
    return jmdict_->sense_info_by_id(id);
}

std::vector<std::string> DictSearch::JMDICT::kanji_by_id(uint32_t id)
{
    RECORD_CALL();
    return jmdict_->kanji_by_id(id);
}

std::vector<uint32_t> DictSearch::JMDICT::cross_refs_by_id(uint32_t id) const
{
    RECORD_CALL();
    return jmdict_->cross_refs_by_id(id);
}

std::vector<uint32_t> DictSearch::JMDICT::homophones_by_reading(const std::string &reb)
{
    RECORD_CALL();
    return jmdict_->homophones_by_reading(reb);
}

std::vector<Search::AntonymRef> DictSearch::JMDICT::antonyms_by_id(uint32_t id) const
{
    RECORD_CALL();
    return jmdict_->antonyms_by_id(id);
}

Nihongo::WordKinds DictSearch::JMDICT::kinds_by_id(uint32_t id)
{
    RECORD_CALL();
    return jmdict_->kinds_by_id(id);
}

std::vector<std::string> DictSearch::JMDICT::all_possible_relevantInfo_values() const
{
    RECORD_CALL();
    return jmdict_->misc_list();
}

std::vector<std::string> DictSearch::JMDICT::all_possible_dialect_values() const
{
    RECORD_CALL();
    return jmdict_->dialect_list();
}

std::vector<std::string> DictSearch::JMDICT::all_possible_fieldOfApplication_values() const
{
    RECORD_CALL();
    return jmdict_->fields_list();
}

std::vector<std::string> DictSearch::JMDICT::all_possible_pos_values() const
{
    RECORD_CALL();
    return jmdict_->pos_list();
}

std::vector<std::string> DictSearch::JMDICT::pos_by_id(uint32_t id)
{
    RECORD_CALL();
    return jmdict_->pos_by_id(id);
}

std::vector<uint32_t> DictSearch::JMDICT::id_by_fieldOfApplication(const std::string &field) const
{
    RECORD_CALL();
    return jmdict_->id_by_field(field);
}

std::vector<uint32_t> DictSearch::JMDICT::id_by_pos(const std::string &pos) const
{
    RECORD_CALL();
    return jmdict_->id_by_pos(pos);
}

std::vector<uint32_t> DictSearch::JMDICT::id_by_relevantInfo(const std::string &misc) const
{
    RECORD_CALL();
    return jmdict_->id_by_misc(misc);
}

std::vector<uint32_t> DictSearch::JMDICT::id_by_dialect(const std::string &dialect) const
{
    RECORD_CALL();
    return jmdict_->id_by_dialect(dialect);
}
} // namespace Search