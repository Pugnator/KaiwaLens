/**
 * @file lemmatizer.cc
 * @brief UniDic-primary lemmatizer implementation (pure — no direct DB dependency).
 */

#include "nihongo/grammar/lemmatizer.hpp"
#include "nihongo/unicode_convert.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace Grammar
{
namespace
{
bool isInflectable(std::string_view pos1)
{
    return pos1 == "動詞" || pos1 == "形容詞" || pos1 == "形状詞" || pos1 == "助動詞";
}

LemmaResult fromEntry(const Search::UniDicEntry &e)
{
    LemmaResult r;
    r.surface = e.surface;
    r.lemma = e.lemma.empty() ? e.surface : e.lemma;
    r.reading = e.lemma_reading;
    r.pos = e.pos1;
    r.conjugation_type = e.conjugation_type;
    r.conjugation_form = e.conjugation_form;
    r.found = true;
    return r;
}

LemmaResult notFound(std::string_view surface)
{
    LemmaResult r;
    r.surface = std::string(surface);
    r.lemma = std::string(surface); // pass-through; caller applies OOV fallback
    r.found = false;                //-V1048
    return r;
}
} // namespace

Lemmatizer::Lemmatizer(const IUniDicSource &source, OovFallback fallback)
    : source_(source), fallback_(std::move(fallback))
{
}

LemmaResult Lemmatizer::lemmatize(std::string_view surface) const
{
    if (surface.empty())
    {
        return notFound(surface);
    }
    const Search::UniDicEntry e = source_.lookup(surface);
    if (!e.found)
    {
        if (fallback_)
        {
            std::string guess = fallback_(surface);
            if (!guess.empty())
            {
                LemmaResult r;
                r.surface = std::string(surface);
                r.lemma = std::move(guess);
                r.found = true;
                r.via_fallback = true;
                return r;
            }
        }
        return notFound(surface);
    }
    LemmaResult r = fromEntry(e);
    // For non-inflectable POS, the lemma is the surface itself (or the lemma field
    // which for nouns often equals the surface).
    if (!isInflectable(e.pos1) && r.lemma.empty())
    {
        r.lemma = std::string(surface);
    }
    return r;
}

std::vector<LemmaResult> Lemmatizer::analyze(std::string_view text) const
{
    // Codepoint view for exact position/length math.
    const std::u32string cp = UnicodeConvert::detail::utf8ToUtf32(text);
    const std::size_t n = cp.size();
    if (n == 0)
    {
        return {};
    }

    // Unknown single-codepoint node penalty: high enough that any real morpheme
    // path is preferred, but finite so all-unknown input still segments.
    constexpr std::int64_t kUnknownPenalty = 100000;
    constexpr std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;

    // Minimum-cost shortest path over a position DAG (0..n).
    std::vector<std::int64_t> best(n + 1, kInf);
    std::vector<std::int32_t> nodes(n + 1, 0); // #morphemes on the best path (tiebreak)
    std::vector<std::size_t> prev(n + 1, 0);
    std::vector<MorphCandidate> chosen(n + 1); // morpheme ending at index
    std::vector<bool> chosenUnknown(n + 1, false);
    best[0] = 0;

    for (std::size_t i = 0; i < n; ++i)
    {
        if (best[i] >= kInf)
        {
            continue;
        }

        const std::string remaining = UnicodeConvert::detail::utf32ToUtf8(cp.substr(i));
        const std::vector<MorphCandidate> cands = source_.commonPrefixes(remaining);

        auto relax = [&](std::size_t j, std::int64_t addCost, const MorphCandidate &cand, bool unknown)
        {
            const std::int64_t candCost = best[i] + addCost;
            const std::int32_t candNodes = nodes[i] + 1;
            // Prefer lower total cost; on ties prefer fewer morphemes (longer matches).
            if (candCost < best[j] || (candCost == best[j] && candNodes < nodes[j]))
            {
                best[j] = candCost;
                nodes[j] = candNodes;
                prev[j] = i;
                chosen[j] = cand;
                chosenUnknown[j] = unknown;
            }
        };

        for (const MorphCandidate &c : cands)
        {
            const std::size_t clen = UnicodeConvert::detail::utf8ToUtf32(c.surface).size();
            if (clen == 0 || i + clen > n)
            {
                continue;
            }
            relax(i + clen, static_cast<std::int64_t>(c.cost), c, false);
        }

        // Unknown fallback node: consume exactly one codepoint.
        relax(i + 1, kUnknownPenalty, MorphCandidate{}, true);
    }

    // Backtrack from n to 0.
    std::vector<LemmaResult> out;
    std::size_t pos = n;
    while (pos > 0)
    {
        const std::size_t p = prev[pos];
        if (chosenUnknown[pos])
        {
            const std::string one = UnicodeConvert::detail::utf32ToUtf8(cp.substr(p, pos - p));
            out.push_back(lemmatize(one)); // routes OOV fallback (hiragana → stemmer)
        }
        else
        {
            const MorphCandidate &c = chosen[pos];
            LemmaResult r;
            r.surface = c.surface;
            r.lemma = c.lemma.empty() ? c.surface : c.lemma;
            r.reading = c.reading;
            r.pos = c.pos;
            r.conjugation_type = c.conjugation_type;
            r.conjugation_form = c.conjugation_form;
            r.found = true;
            out.push_back(std::move(r));
        }
        pos = p;
    }
    std::reverse(out.begin(), out.end());
    return out;
}
} // namespace Grammar
