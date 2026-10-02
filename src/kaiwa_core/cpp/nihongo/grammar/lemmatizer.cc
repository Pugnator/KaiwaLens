/**
 * @file lemmatizer.cc
 * @brief UniDic-primary lemmatizer implementation (pure — no direct DB dependency).
 */

#include "nihongo/grammar/lemmatizer.hh"
#include "nihongo/unicode_convert.hh"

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
    // The source may answer by lemma (the corpus answers チ with the row 池,
    // whose lemma is チ); the surface is still the text asked about, or an
    // analysis stops spelling its line (spec 034 R2).
    r.surface = std::string(surface);
    // For non-inflectable POS, the lemma is the surface itself (or the lemma field
    // which for nouns often equals the surface).
    if (!isInflectable(e.pos1) && r.lemma.empty())
    {
        r.lemma = std::string(surface);
    }
    return r;
}

std::vector<Lemmatizer::PathStep> Lemmatizer::bestPath(std::string_view text, bool useJoins) const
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
    constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();

    // With the corpus's joining costs (spec 033) a step costs its word plus
    // how well it joins the word before, so the best path to a position
    // depends on how the last word ends: one state per right context, as
    // MeCab keeps it. Without them every row folds to its surface's lowest
    // cost and one state a position - the unigram search this always was,
    // step for step (an old corpus keeps its answers).
    const bool joins = useJoins && source_.hasJoins();
    constexpr std::int32_t kUnknownContext = -1; // an unknown codepoint joins at no cost

    struct State
    {
        std::int64_t cost;
        std::int32_t nodes;    // morphemes on the path (tiebreak: fewer)
        std::size_t prevPos;   // where the last morpheme starts
        std::size_t prevState; // the state at prevPos it came from
        std::int32_t leftId;   // the last morpheme's contexts
        std::int32_t rightId;
        bool unknown;
    };
    std::vector<std::vector<State>> states(n + 1);
    states[0].push_back({0, 0, 0, kNone, 0, 0, false}); // the beginning of text is context 0

    for (std::size_t i = 0; i < n; ++i)
    {
        if (states[i].empty())
        {
            continue;
        }
        const std::string remaining = UnicodeConvert::detail::utf32ToUtf8(cp.substr(i));
        // The path is chosen by costs alone; the rows of the morphemes it
        // keeps are read after (2026-10-01: the rows of every prefix at
        // every position were most of what a line cost the scan).
        std::vector<LatticeRow> rows;
        if (joins)
        {
            rows = source_.commonPrefixRows(remaining);
        }
        else
        {
            for (const auto &[clen, cost] : source_.commonPrefixCosts(remaining))
            {
                rows.push_back({clen, 0, 0, cost});
            }
        }

        auto relax = [&](std::size_t j, std::int32_t leftId, std::int32_t rightId, std::int64_t wordCost, bool unknown)
        {
            // The cheapest way into this morpheme from the states at i.
            std::size_t from = kNone;
            std::int64_t best = 0;
            std::int32_t bestNodes = 0;
            for (std::size_t k = 0; k < states[i].size(); ++k)
            {
                const State &s = states[i][k];
                std::int64_t c = s.cost + wordCost;
                if (joins && !unknown && !s.unknown)
                {
                    c += source_.joinCost(s.rightId, leftId);
                }
                const std::int32_t nodes = s.nodes + 1;
                if (from == kNone || c < best || (c == best && nodes < bestNodes))
                {
                    from = k;
                    best = c;
                    bestNodes = nodes;
                }
            }
            // One state per right context at j (one in all without joins).
            const std::int32_t key = !joins ? 0 : unknown ? kUnknownContext : rightId;
            for (State &s : states[j])
            {
                const std::int32_t sKey = !joins ? 0 : s.unknown ? kUnknownContext : s.rightId;
                if (sKey == key)
                {
                    // Prefer lower total cost; on ties prefer fewer morphemes (longer matches).
                    if (best < s.cost || (best == s.cost && bestNodes < s.nodes))
                    {
                        s = {best, bestNodes, i, from, leftId, rightId, unknown};
                    }
                    return;
                }
            }
            states[j].push_back({best, bestNodes, i, from, leftId, rightId, unknown});
        };

        for (const LatticeRow &row : rows)
        {
            if (row.codepoints == 0 || i + row.codepoints > n)
            {
                continue;
            }
            relax(i + row.codepoints, row.left_id, row.right_id, static_cast<std::int64_t>(row.cost), false);
        }

        // Unknown fallback node: consume exactly one codepoint.
        relax(i + 1, 0, 0, kUnknownPenalty, true);
    }

    // The end of text is context 0 too.
    std::size_t last = kNone;
    std::int64_t lastCost = 0;
    std::int32_t lastNodes = 0;
    for (std::size_t k = 0; k < states[n].size(); ++k)
    {
        const State &s = states[n][k];
        const std::int64_t c = s.cost + (joins && !s.unknown ? source_.joinCost(s.rightId, 0) : 0);
        if (last == kNone || c < lastCost || (c == lastCost && s.nodes < lastNodes))
        {
            last = k;
            lastCost = c;
            lastNodes = s.nodes;
        }
    }

    // Backtrack from n to 0.
    std::vector<PathStep> out;
    std::size_t pos = n;
    std::size_t at = last;
    while (pos > 0 && at != kNone)
    {
        const State &s = states[pos][at];
        const std::size_t p = s.prevPos;
        out.push_back({UnicodeConvert::detail::utf32ToUtf8(cp.substr(p, pos - p)), s.leftId, s.rightId, s.unknown});
        pos = p;
        at = s.prevState;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

std::vector<Lemmatizer::PathStep> Lemmatizer::analyzeContexts(std::string_view text) const
{
    return bestPath(text);
}

std::vector<LemmaResult> Lemmatizer::analyze(std::string_view text) const
{
    return resultsOf(bestPath(text), source_.hasJoins());
}

std::vector<LemmaResult> Lemmatizer::analyzeByWordCosts(std::string_view text) const
{
    return resultsOf(bestPath(text, false), false);
}

std::vector<LemmaResult> Lemmatizer::resultsOf(const std::vector<PathStep> &path, bool joins) const
{
    std::vector<LemmaResult> out;
    for (const PathStep &step : path)
    {
        if (step.unknown)
        {
            out.push_back(lemmatize(step.surface)); // routes OOV fallback (hiragana → stemmer)
            continue;
        }
        const MorphCandidate c = joins ? source_.morphemeByContexts(step.surface, step.left_id, step.right_id)
                                       : source_.morpheme(step.surface);
        LemmaResult r;
        r.surface = step.surface; // the text the step covers, as above
        r.lemma = c.lemma.empty() ? step.surface : c.lemma;
        r.reading = c.reading;
        r.pos = c.pos;
        r.conjugation_type = c.conjugation_type;
        r.conjugation_form = c.conjugation_form;
        r.found = true;
        out.push_back(std::move(r));
    }
    return out;
}
} // namespace Grammar
