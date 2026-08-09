/**
 * @file unidic_lemmatizer_source.hpp
 * @brief Concrete IUniDicSource backed by Search::DictSearch::UNIDICT.
 *
 * Intended for production use in the CLI and Lua layer. Unit tests use
 * MockUniDic instead so no database is required.
 */

#pragma once

#include "nihongo/grammar/lemmatizer.hpp"
#include "dict_search.hpp"
#include "nihongo/unicode_convert.hpp"

namespace Grammar
{
/**
 * @brief Production IUniDicSource that delegates to Search::DictSearch::UNIDICT.
 *
 * Holds a raw pointer to UNIDICT (owned externally by a DictSearch instance).
 * The caller must ensure the DictSearch outlives this object.
 *
 * longestPrefix() probes decreasing codepoint-length prefixes via id_by_surface
 * until a match is found. For typical Japanese verb phrases this is O(prefix_len)
 * DB queries.
 */
class UniDicLemmatizerSource : public IUniDicSource
{
  public:
    explicit UniDicLemmatizerSource(Search::DictSearch::UNIDICT *unidict) : unidict_(unidict)
    {
    }

    Search::UniDicEntry lookup(std::string_view surface) const override
    {
        if (!unidict_)
        {
            return {};
        }
        return unidict_->lookup_first(std::string(surface));
    }

    std::string longestPrefix(std::string_view text) const override
    {
        if (!unidict_ || text.empty())
        {
            return {};
        }
        const std::u32string cp32 = UnicodeConvert::detail::utf8ToUtf32(text);
        for (std::size_t len = cp32.size(); len >= 1; --len)
        {
            const std::string candidate = UnicodeConvert::detail::utf32ToUtf8(cp32.substr(0, len));
            if (!unidict_->id_by_surface(candidate).empty())
            {
                return candidate;
            }
        }
        return {};
    }

    std::vector<MorphCandidate> commonPrefixes(std::string_view text) const override
    {
        std::vector<MorphCandidate> out;
        if (!unidict_ || text.empty())
        {
            return out;
        }
        const std::vector<Search::UniDicMorpheme> rows = unidict_->common_prefix_morphemes(std::string(text));
        out.reserve(rows.size());
        for (const Search::UniDicMorpheme &m : rows)
        {
            MorphCandidate c;
            c.surface = m.surface;
            c.lemma = m.lemma;
            c.reading = m.lemma_reading;
            c.pos = m.pos1;
            c.conjugation_type = m.conjugation_type;
            c.conjugation_form = m.conjugation_form;
            c.cost = m.cost;
            out.push_back(std::move(c));
        }
        return out;
    }

  private:
    Search::DictSearch::UNIDICT *unidict_; // non-owning
};
} // namespace Grammar
