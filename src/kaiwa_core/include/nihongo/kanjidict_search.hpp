#pragma once

#include "dicts/corpus_base.hpp"
#include "dicts/query_cache.hpp"

namespace Search
{
class KanjiDictSearch
{
  public:
    using Ptr = std::unique_ptr<KanjiDictSearch>;
    explicit KanjiDictSearch(Nihongo::CorpusBase *corpus) : base_(corpus)
    {
    }

    uint32_t id_by_literal(const char32_t literal) const;
    uint32_t id_by_UCS(const uint32_t ucs) const;
    uint32_t UCS_by_id(const uint32_t id) const;
    uint32_t id_by_literal(const std::string &literal) const;
    uint32_t freq(uint32_t id) const;
    uint32_t grade(uint32_t id) const;
    uint32_t jlpt(uint32_t id) const;
    uint32_t strokes_number(uint32_t id) const;

    std::string literal(uint32_t id) const;

    std::vector<uint32_t> id_list() const;
    std::vector<uint32_t> list_by_stroke_number(uint32_t strokes) const;
    std::vector<uint32_t> list_by_jlpt(uint32_t jlpt) const;
    std::vector<uint32_t> list_by_grade(uint32_t grade) const;
    std::vector<uint32_t> list_by_freq(uint32_t freq, uint32_t range = 1) const;
    std::vector<uint32_t> id_list_in_string(const std::string &literal) const;
    std::vector<std::string> kun(uint32_t id) const;
    std::vector<std::string> meaning(uint32_t id) const;
    std::vector<std::string> nanori(uint32_t id) const;
    std::vector<std::string> on(uint32_t id) const;

  private:
    Nihongo::CorpusBase *base_;
    mutable Nihongo::PreparedStatementCache stmtCache_;
    mutable Nihongo::UintCache idByLiteralCache_{512};
    mutable Nihongo::StringVecCache meaningCache_{512};
    mutable Nihongo::StringVecCache kunCache_{512};
    mutable Nihongo::StringVecCache onCache_{512};
};
} // namespace Search