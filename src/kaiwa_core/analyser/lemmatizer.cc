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
/// One way into a position of the lattice: the best path ending there in
/// one right context.
struct PathState
{
    std::int64_t cost;
    std::int32_t nodes;    // morphemes on the path (tiebreak: fewer)
    std::size_t prevPos;   // where the last morpheme starts
    std::size_t prevState; // the state at prevPos it came from
    std::int32_t leftId;   // the last morpheme's contexts
    std::int32_t rightId;
    bool unknown;              // the one-codepoint fallback
    std::int32_t unknownClass; // a word the dictionary lacks: its class and row (spec 034)
    std::int32_t unknownRow;
};

/// The search's buffers, kept between calls on a thread (spec 038): the
/// states of every position and the rows of one were allocated anew at
/// every position of every line. A search inside a search (a source that
/// asks the analyser) takes buffers of its own.
thread_local int32_t t_pathDepth = 0;
thread_local std::vector<std::vector<PathState>> t_states;
thread_local std::vector<LatticeRow> t_rows;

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

std::vector<Lemmatizer::PathStep> Lemmatizer::bestPath(std::string_view text, bool useJoins, const FirstWord *first,
                                                       std::int64_t *cost) const
{
    // Codepoint view for exact position/length math, and the same text as
    // UTF-8 with each codepoint's byte offset: the rest of the line at a
    // position is a view of it, where it was converted anew at each one.
    const std::u32string cp = UnicodeConvert::detail::utf8ToUtf32(text);
    const std::size_t n = cp.size();
    if (n == 0)
    {
        return {};
    }
    const std::string utf8 = UnicodeConvert::detail::utf32ToUtf8(cp);
    std::vector<std::size_t> byteAt(n + 1, 0);
    for (std::size_t i = 0; i < n; ++i)
    {
        const char32_t c = cp[i];
        byteAt[i + 1] = byteAt[i] + (c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4);
    }
    const auto slice = [&utf8, &byteAt](std::size_t from, std::size_t to)
    { return std::string_view(utf8).substr(byteAt[from], byteAt[to] - byteAt[from]); };

    struct Depth
    {
        Depth()
        {
            ++t_pathDepth;
        }
        ~Depth()
        {
            --t_pathDepth;
        }
        Depth(const Depth &) = delete;
        Depth &operator=(const Depth &) = delete;
    } depth;
    std::vector<std::vector<PathState>> ownStates;
    std::vector<LatticeRow> ownRows;
    std::vector<std::vector<PathState>> &states = t_pathDepth == 1 ? t_states : ownStates;
    std::vector<LatticeRow> &rows = t_pathDepth == 1 ? t_rows : ownRows;
    if (states.size() < n + 1)
    {
        states.resize(n + 1);
    }
    for (std::size_t i = 0; i <= n; ++i)
    {
        states[i].clear();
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

    using State = PathState;
    states[0].push_back({0, 0, 0, kNone, 0, 0, false, -1, -1}); // the beginning of text is context 0

    // Words the dictionary lacks (spec 034): where no dictionary word starts,
    // or where the character's class says to try anyway, a run of the class
    // is offered as a word of its own with each of the class's rows, as
    // MeCab offers it; the costs then decide. The classes are Lua's
    // (char_classes.lua), the rows the corpus's (UniDicUnknown).
    const CharClasses *classes = source_.charClasses();
    constexpr std::size_t kMaxGroup = 24; // MeCab's max-grouping-size

    // A run of a class that is one word (spec 037: digits; 2010 is a number,
    // not 2, 0, 1, 0) is sealed: no word starts or ends inside it, so only
    // the run as a whole crosses it. Only where the corpus gives the class
    // a cost, or nothing could cross it at all.
    std::vector<char> sealed(n + 1, 0);
    if (classes)
    {
        for (std::size_t j = 1; j < n; ++j)
        {
            const std::uint8_t cls = classes->classOf(cp[j]);
            if (classes->classes[cls].whole && classes->isKindOf(cp[j - 1], cls) && !source_.unknownRows(cls).empty())
            {
                sealed[j] = 1;
            }
        }
    }

    for (std::size_t i = 0; i < n; ++i)
    {
        if (states[i].empty() || sealed[i])
        {
            continue;
        }
        const std::string_view remaining = slice(i, n);
        // The path is chosen by costs alone; the rows of the morphemes it
        // keeps are read after (2026-10-01: the rows of every prefix at
        // every position were most of what a line cost the scan).
        rows.clear();
        if (joins)
        {
            source_.appendPrefixRows(remaining, rows);
        }
        else
        {
            for (const auto &[clen, wordCost] : source_.commonPrefixCosts(remaining))
            {
                rows.push_back({clen, 0, 0, wordCost});
            }
        }
        // A path that must open with a given row (readings(), spec 037)
        // takes only that row at the start: no other, and no unknown word.
        const bool forced = i == 0 && first != nullptr;
        if (forced)
        {
            std::erase_if(rows,
                          [first](const LatticeRow &row)
                          {
                              return row.codepoints != first->codepoints || row.left_id != first->left_id ||
                                     row.right_id != first->right_id;
                          });
        }

        auto relax = [&](std::size_t j, std::int32_t leftId, std::int32_t rightId, std::int64_t wordCost, bool unknown,
                         std::int32_t unknownClass = -1, std::int32_t unknownRow = -1)
        {
            if (sealed[j])
            {
                return; // it would end inside a run that is one word
            }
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
                        s = {best, bestNodes, i, from, leftId, rightId, unknown, unknownClass, unknownRow};
                    }
                    return;
                }
            }
            states[j].push_back({best, bestNodes, i, from, leftId, rightId, unknown, unknownClass, unknownRow});
        };

        for (const LatticeRow &row : rows)
        {
            if (row.codepoints == 0 || i + row.codepoints > n)
            {
                continue;
            }
            relax(i + row.codepoints, row.left_id, row.right_id, static_cast<std::int64_t>(row.cost), false);
        }

        if (classes && !forced)
        {
            const std::uint8_t cls = classes->classOf(cp[i]);
            const CharClasses::Class &info = classes->classes[cls];
            const std::vector<UnknownRow> &unknownRows = source_.unknownRows(cls);
            if (!unknownRows.empty() && (rows.empty() || info.invoke))
            {
                // A run that is one word is offered whole, however long.
                std::size_t runEnd = i + 1;
                while (runEnd < n && (info.whole || runEnd - i <= kMaxGroup) && classes->isKindOf(cp[runEnd], cls))
                {
                    ++runEnd;
                }
                const auto offer = [&](std::size_t j)
                {
                    for (std::size_t r = 0; r < unknownRows.size(); ++r)
                    {
                        const UnknownRow &u = unknownRows[r];
                        relax(j, u.left_id, u.right_id, u.cost, false, cls, static_cast<std::int32_t>(r));
                    }
                };
                const bool grouped = info.group && (info.whole || runEnd - i <= kMaxGroup);
                if (grouped)
                {
                    offer(runEnd);
                }
                for (int32_t length = 1; length <= info.length; ++length)
                {
                    const std::size_t j = i + static_cast<std::size_t>(length);
                    if (j > runEnd)
                    {
                        break;
                    }
                    if (!(grouped && j == runEnd))
                    {
                        offer(j);
                    }
                }
            }
        }

        // Unknown fallback node: consume exactly one codepoint. The last
        // resort, priced so that any word above is preferred.
        if (!forced)
        {
            relax(i + 1, 0, 0, kUnknownPenalty, true);
        }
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

    if (cost != nullptr && last != kNone)
    {
        *cost = lastCost;
    }

    // Backtrack from n to 0.
    std::vector<PathStep> out;
    std::size_t pos = n;
    std::size_t at = last;
    while (pos > 0 && at != kNone)
    {
        const State &s = states[pos][at];
        const std::size_t p = s.prevPos;
        out.push_back({std::string(slice(p, pos)), s.leftId, s.rightId, s.unknown, s.unknownClass, s.unknownRow});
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

std::vector<Lemmatizer::Reading> Lemmatizer::readings(std::string_view text, std::int64_t margin) const
{
    const bool joins = source_.hasJoins();
    std::int64_t bestCost = 0;
    const std::vector<PathStep> best = bestPath(text, true, nullptr, &bestCost);
    if (best.empty())
    {
        return {};
    }
    struct Found
    {
        std::int64_t cost;
        std::vector<PathStep> path;
    };
    std::vector<Found> found{{bestCost, best}};

    // Every other row the first word can take, each with the cheapest path
    // that opens with it (one a row: rows of one surface and contexts are one).
    std::vector<LatticeRow> rows;
    if (joins)
    {
        rows = source_.commonPrefixRows(text);
    }
    else
    {
        for (const auto &[clen, wordCost] : source_.commonPrefixCosts(text))
        {
            rows.push_back({clen, 0, 0, wordCost});
        }
    }
    const std::size_t bestLength = UnicodeConvert::detail::utf8ToUtf32(best.front().surface).size();
    std::vector<FirstWord> tried;
    for (const LatticeRow &row : rows)
    {
        const FirstWord word{row.codepoints, row.left_id, row.right_id};
        const auto same = [&word](const FirstWord &other)
        {
            return other.codepoints == word.codepoints && other.left_id == word.left_id &&
                   other.right_id == word.right_id;
        };
        const bool isBest = !best.front().unknown && best.front().unknownRow < 0 && bestLength == word.codepoints &&
                            best.front().left_id == word.left_id && best.front().right_id == word.right_id;
        if (isBest || std::any_of(tried.begin(), tried.end(), same))
        {
            continue;
        }
        tried.push_back(word);
        std::int64_t pathCost = 0;
        std::vector<PathStep> path = bestPath(text, true, &word, &pathCost);
        if (!path.empty() && pathCost - bestCost <= margin)
        {
            found.push_back({pathCost, std::move(path)});
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.cost < b.cost; });

    std::vector<Reading> out;
    out.reserve(found.size());
    for (const Found &f : found)
    {
        out.push_back({f.cost, resultsOf(f.path, joins)});
    }
    return out;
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
        if (step.unknownRow >= 0)
        {
            // A word the dictionary lacks: what lemmatize() knows of it (the
            // fallback still reads hiragana), else unknown, as its class's row
            // calls it.
            LemmaResult r = lemmatize(step.surface);
            if (!r.found)
            {
                const auto &rows = source_.unknownRows(static_cast<std::uint8_t>(step.unknownClass));
                if (static_cast<std::size_t>(step.unknownRow) < rows.size())
                {
                    r.pos = rows[static_cast<std::size_t>(step.unknownRow)].pos1;
                }
            }
            out.push_back(std::move(r));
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
