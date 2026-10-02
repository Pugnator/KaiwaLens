/**
 * @file unidic_lemmatizer_source.hh
 * @brief Concrete IUniDicSource backed by Search::DictSearch::UNIDICT.
 *
 * Intended for production use in the CLI and Lua layer. Unit tests use
 * MockUniDic instead so no database is required.
 */

#pragma once

#include "nihongo/grammar/lemmatizer.hh"
#include "dict_search.hh"
#include "nihongo/unicode_convert.hh"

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

    bool hasJoins() const override
    {
        return unidict_ && unidict_->has_joins();
    }

    std::int32_t joinCost(std::int32_t rightId, std::int32_t leftId) const override
    {
        return unidict_ ? unidict_->join_cost(rightId, leftId) : 0;
    }

    std::vector<LatticeRow> commonPrefixRows(std::string_view text) const override
    {
        std::vector<LatticeRow> out;
        if (!unidict_ || text.empty())
        {
            return out;
        }
        for (const Search::UniDicPrefixRow &row : unidict_->common_prefix_rows(std::string(text)))
        {
            out.push_back({row.codepoints, row.left_id, row.right_id, row.cost});
        }
        return out;
    }

    MorphCandidate morphemeByContexts(std::string_view surface, std::int32_t leftId,
                                      std::int32_t rightId) const override
    {
        if (!unidict_ || surface.empty())
        {
            return {};
        }
        const std::optional<Search::UniDicMorpheme> m =
            unidict_->morpheme_by_contexts(std::string(surface), leftId, rightId);
        if (!m)
        {
            return morpheme(surface);
        }
        MorphCandidate c;
        c.surface = m->surface;
        c.lemma = m->lemma;
        c.reading = m->lemma_reading;
        c.pos = m->pos1;
        c.conjugation_type = m->conjugation_type;
        c.conjugation_form = m->conjugation_form;
        c.cost = m->cost;
        return c;
    }

    std::vector<std::pair<std::size_t, std::int32_t>> commonPrefixCosts(std::string_view text) const override
    {
        if (!unidict_ || text.empty())
        {
            return {};
        }
        return unidict_->common_prefix_costs(std::string(text));
    }

    MorphCandidate morpheme(std::string_view surface) const override
    {
        MorphCandidate c;
        if (!unidict_ || surface.empty())
        {
            return c;
        }
        if (const auto m = unidict_->min_cost_morpheme(std::string(surface)))
        {
            c.surface = m->surface;
            c.lemma = m->lemma;
            c.reading = m->lemma_reading;
            c.pos = m->pos1;
            c.conjugation_type = m->conjugation_type;
            c.conjugation_form = m->conjugation_form;
            c.cost = m->cost;
        }
        return c;
    }

  private:
    Search::DictSearch::UNIDICT *unidict_; // non-owning
};
} // namespace Grammar
