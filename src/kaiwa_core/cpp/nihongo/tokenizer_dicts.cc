/**
 * @file tokenizer_dicts.cc
 * @brief ITokenizerDict adapters over the corpus dictionaries (JMdict / UniDic).
 */

#include "nihongo/tokenizer_dicts.hh"

#include "nihongo/unicode_convert.hh"
#include "logger/log.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace Tokenizer
{
namespace
{
std::string toUtf8(std::u32string_view word)
{
    return UnicodeConvert::detail::utf32ToUtf8(std::u32string(word));
}

// ── In-memory surface index (issue #268) ─────────────────────────────
//
// Max-matching probes up to max_word_length substrings per position, and
// contains() used to cost two SQL queries per probe — hundreds of round
// trips per subtitle line. JMdict's ~300k distinct surface forms fit in a
// few tens of MB, so membership is answered from one process-wide hash
// set, built once on first use. lookupId()/frequency() stay on SQL: they
// run roughly once per *emitted token*, not per probe.
//
// Process-wide because every JMDictTokenizerDict wraps the same corpus
// database. Falls back to per-probe SQL when the bulk load yields nothing
// (unpopulated or unreadable dictionary).

struct U32Hash
{
    using is_transparent = void;
    std::size_t operator()(std::u32string_view s) const noexcept
    {
        return std::hash<std::u32string_view>{}(s);
    }
};

struct U32Eq
{
    using is_transparent = void;
    bool operator()(std::u32string_view a, std::u32string_view b) const noexcept
    {
        return a == b;
    }
};

struct SurfaceIndex
{
    std::once_flag once;
    std::unordered_set<std::u32string, U32Hash, U32Eq> forms;
    bool ready = false;
};

SurfaceIndex &surfaceIndex()
{
    static SurfaceIndex index; // NOSONAR — process-wide by design, see above
    return index;
}

void buildSurfaceIndex(Search::DictSearch::JMDICT &jm)
{
    auto &index = surfaceIndex();
    const auto t0 = std::chrono::steady_clock::now();

    std::vector<std::string> surfaces = jm.all_surface_forms();
    index.forms.reserve(surfaces.size());
    for (const std::string &surface : surfaces)
    {
        std::u32string cp = UnicodeConvert::detail::utf8ToUtf32(surface);
        if (!cp.empty())
        {
            index.forms.insert(std::move(cp));
        }
    }

    index.ready = !index.forms.empty();
    const auto t1 = std::chrono::steady_clock::now();
    LOG_INFO("Tokenizer surface index: {} forms in {:.0f} ms{}\n", index.forms.size(),
             std::chrono::duration<double, std::milli>(t1 - t0).count(),
             index.ready ? "" : " (empty — falling back to per-probe SQL)");
}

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
            const int nn = (tags[pos + 2] - '0') * 10 + (tags[pos + 3] - '0');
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
    auto &index = surfaceIndex();
    std::call_once(index.once, [jmdict] { buildSurfaceIndex(*jmdict); });
    if (!index.ready)
    {
        return std::nullopt;
    }
    return index.forms.contains(UnicodeConvert::detail::utf8ToUtf32(utf8));
}

bool JMDictTokenizerDict::contains(std::u32string_view word) const
{
    if (jm_ == nullptr)
    {
        return false;
    }

    auto &index = surfaceIndex();
    std::call_once(index.once, [this] { buildSurfaceIndex(*jm_); });
    if (index.ready)
    {
        return index.forms.contains(word);
    }

    // Fallback: per-probe SQL (unpopulated dictionary or failed bulk load).
    const std::string s = toUtf8(word);
    return !jm_->id_by_kanji(s).empty() || !jm_->id_by_reading(s).empty();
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
