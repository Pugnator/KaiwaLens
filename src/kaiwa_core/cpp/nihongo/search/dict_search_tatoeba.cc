#include <locale>
#include <codecvt>
#include <regex>
#include <iostream>
#include <cstddef>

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
DictSearch::TATOEBA::TATOEBA(Nihongo::CorpusBase *base)
{
    RECORD_CALL();
    tatoeba_ = std::make_unique<TatoebaSearch>(base);
}

DictSearch::TATOEBA::~TATOEBA()
{
    RECORD_CALL();
}

std::vector<uint32_t> DictSearch::TATOEBA::random_translated_examples(std::size_t count) const
{
    return tatoeba_->random_translated_examples(count);
}

std::vector<uint32_t> DictSearch::TATOEBA::examples_containing(const std::string &text, std::size_t limit) const
{
    return tatoeba_->examples_containing(text, limit);
}

std::vector<uint32_t> DictSearch::TATOEBA::translated_examples_exactly(const std::string &sentence) const
{
    return tatoeba_->translated_examples_exactly(sentence);
}

std::string DictSearch::TATOEBA::tatoeba_example(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->tatoeba_example(id);
}

std::vector<uint32_t> DictSearch::TATOEBA::examples_for_plain_form(const std::string &plain_form,
                                                                   std::size_t limit) const
{
    RECORD_CALL();
    return tatoeba_->examples_for_plain_form(plain_form, limit);
}

std::vector<std::pair<std::string, std::string>> DictSearch::TATOEBA::words_of_sentence(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->words_of_sentence(id);
}

std::vector<uint32_t> DictSearch::TATOEBA::sentence_ids() const
{
    RECORD_CALL();
    return tatoeba_->sentence_ids();
}

std::vector<uint32_t> DictSearch::TATOEBA::voiced_examples_for_plain_form(const std::string &plain_form,
                                                                          std::size_t limit) const
{
    RECORD_CALL();
    return tatoeba_->voiced_examples_for_plain_form(plain_form, limit);
}

std::vector<uint32_t> DictSearch::TATOEBA::examples_for_reading(const std::string &reading, std::size_t limit) const
{
    RECORD_CALL();
    return tatoeba_->example_ids_by_reading(reading, limit);
}

std::vector<uint32_t> DictSearch::TATOEBA::voiced_examples_for_reading(const std::string &reading,
                                                                       std::size_t limit) const
{
    RECORD_CALL();
    return tatoeba_->example_ids_by_reading_with_audio(reading, limit);
}

std::vector<uint32_t> DictSearch::TATOEBA::examples_for_inflected_form(const std::string &inflected) const
{
    RECORD_CALL();
    return tatoeba_->example_ids_by_inflected_form(inflected);
}

std::vector<uint32_t> DictSearch::TATOEBA::voiced_examples_for_inflected_form(const std::string &inflected) const
{
    RECORD_CALL();
    return tatoeba_->example_ids_by_inflected_form_with_audio(inflected);
}

std::vector<uint32_t> DictSearch::TATOEBA::examples_by_english_text(const std::string &english_text,
                                                                    std::size_t limit) const
{
    RECORD_CALL();
    return tatoeba_->examples_by_english_text(english_text, limit);
}

std::vector<std::string> DictSearch::TATOEBA::tatoeba_translation_eng(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->tatoeba_translation_eng(id);
}

std::vector<std::pair<uint32_t, std::string>> DictSearch::TATOEBA::tatoeba_translations_eng(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->tatoeba_translations_eng(id);
}

std::vector<std::string> DictSearch::TATOEBA::tatoeba_translation_rus(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->tatoeba_translation_rus(id);
}

uint32_t DictSearch::TATOEBA::audio_for_example(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->audio_for_example(id);
}

std::string DictSearch::TATOEBA::url_for_audio_example(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->url_for_audio_example(id);
}

std::string DictSearch::TATOEBA::author_for_audio_example(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->author_for_audio_example(id);
}

std::string DictSearch::TATOEBA::license_for_audio_example(uint32_t id) const
{
    RECORD_CALL();
    return tatoeba_->license_for_audio_example(id);
}

std::vector<uint32_t> DictSearch::TATOEBA::search(SearchRequest::Ptr request) const
{
    RECORD_CALL();
    return tatoeba_->search(std::move(request));
}
} // namespace Search