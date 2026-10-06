/**
 * @file tokenizer_dicts.cc
 * @brief ITokenizerDict adapters over the corpus dictionaries (JMdict / UniDic).
 */

#include "nihongo/tokenizer_dicts.hh"
#include "nihongo/search/impl/jmdict_surfaces.hh"

#include "nihongo/unicode_convert.hh"
#include "logger/log.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace Tokenizer
{
namespace
{
std::string toUtf8(std::u32string_view word)
{
    return UnicodeConvert::detail::utf32ToUtf8(std::u32string(word));
}

// ── Membership (issue #268, spec 038) ───────────────────────────────
//
// Max-matching probes up to max_word_length substrings per position, and
// contains() used to cost two SQL queries per probe. Membership is answered
// from the corpus's map of every keb and reb (JmdictSearch::surfaceMap,
// read with the engine tables); until spec 038 the set was built by SQL at
// every start (1.1 s). lookupId()/frequency() stay on SQL: they run roughly
// once per *emitted token*, not per probe.

// Convert JMdict priority markers (news1/ichi1/spec1/gai1, nf01..nf48) into a
// relative frequency score where higher means more common.
std::uint32_t priorityScore(std::string_view tags)
{
    if (tags.empty())
    {
        return 0;
    }
    std::uint32_t score = 0;
    auto has = [&](std::string_view needle) { return tags.find(needle) != std::string_view::npos; };

    if (has("news1") || has("ichi1") || has("spec1") || has("gai1"))
    {
        score += 50;
    }
    if (has("news2") || has("ichi2") || has("spec2") || has("gai2"))
    {
        score += 20;
    }
    // nfXX buckets: nf01 (most frequent) .. nf48 (least). Contribute (49 - XX).
    for (std::size_t pos = tags.find("nf"); pos != std::string_view::npos; pos = tags.find("nf", pos + 2))
    {
        if (pos + 3 < tags.size() && tags[pos + 2] >= '0' && tags[pos + 2] <= '9' && tags[pos + 3] >= '0' &&
            tags[pos + 3] <= '9')
        {
            const int32_t nn = (tags[pos + 2] - '0') * 10 + (tags[pos + 3] - '0');
            if (nn >= 1 && nn <= 48)
            {
                score += static_cast<std::uint32_t>(49 - nn);
            }
        }
    }
    return score;
}
} // namespace

// ── JMdict ─────────────────────────────────────────────────────────────

JMDictTokenizerDict::JMDictTokenizerDict(Search::DictSearch::JMDICT *jmdict) : jm_(jmdict)
{
}

std::optional<bool> indexedSurface(Search::DictSearch::JMDICT *jmdict, std::string_view utf8)
{
    if (jmdict == nullptr)
    {
        return std::nullopt;
    }
    // The corpus's own map of every keb and reb (spec 038): read with the
    // engine tables, where the set below was built by SQL at start.
    const auto map = jmdict->surfaceMap();
    if (!map)
    {
        return std::nullopt;
    }
    return map->find(utf8).has_value();
}

bool JMDictTokenizerDict::contains(std::u32string_view word) const
{
    if (jm_ == nullptr)
    {
        return false;
    }

    // The corpus's map of every keb and reb (spec 038); a corpus without it
    // is refused where it is opened, and nothing is found here.
    const auto map = jm_->surfaceMap();
    return map && map->find(toUtf8(word)).has_value();
}

std::optional<std::uint32_t> JMDictTokenizerDict::lookupId(std::u32string_view word) const
{
    if (jm_ == nullptr)
    {
        return std::nullopt;
    }
    const std::string s = toUtf8(word);
    std::vector<std::uint32_t> ids = jm_->id_by_kanji(s);
    if (ids.empty())
    {
        ids = jm_->id_by_reading(s);
    }
    if (ids.empty())
    {
        return std::nullopt;
    }
    return ids.front();
}

std::uint32_t JMDictTokenizerDict::frequency(std::u32string_view word) const
{
    if (jm_ == nullptr)
    {
        return 0;
    }
    // Use the most common single homophone, not the sum across entries.
    std::uint32_t best = 0;
    for (const std::string &tags : jm_->priority_tags(toUtf8(word)))
    {
        best = (std::max)(best, priorityScore(tags));
    }
    return best;
}

} // namespace Tokenizer
