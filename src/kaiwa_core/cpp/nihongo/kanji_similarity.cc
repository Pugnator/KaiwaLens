/**
 * @file kanji_similarity.cc
 * @brief Component-overlap similarity between kanji (#176).
 */

#include "nihongo/kanji_similarity.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <SQLiteCpp/SQLiteCpp.h>

#include <chrono>

#include <algorithm>
#include <cstdlib>
#include <map>

namespace Nihongo
{

float kanjiSimilarity(const KanjiComponents &a, const KanjiComponents &b)
{
    if (a.parts.empty() || b.parts.empty() || a.codepoint == b.codepoint)
    {
        return 0.0f;
    }

    // Multiset intersection / union via per-element counts.
    std::map<std::string, int32_t> countA;
    for (const auto &p : a.parts)
    {
        ++countA[p];
    }
    std::map<std::string, int32_t> countB;
    for (const auto &p : b.parts)
    {
        ++countB[p];
    }

    std::size_t intersection = 0;
    for (const auto &[part, n] : countA)
    {
        if (const auto it = countB.find(part); it != countB.end())
        {
            intersection += static_cast<std::size_t>((std::min)(n, it->second));
        }
    }
    const std::size_t unionSize = a.parts.size() + b.parts.size() - intersection;
    if (unionSize == 0)
    {
        return 0.0f;
    }
    const float jaccard = static_cast<float>(intersection) / static_cast<float>(unionSize);

    // Stroke damping: pairs sharing a component but differing wildly in bulk
    // (一/十 both reduce to almost nothing; 口/器) are not what a learner
    // confuses. Capped so a large but real difference — 話/語 style pairs
    // with heavy added components — is discounted, not erased.
    float strokeFactor = 1.0f;
    if (a.strokes > 0 && b.strokes > 0)
    {
        const auto delta =
            static_cast<float>(std::abs(static_cast<int32_t>(a.strokes) - static_cast<int32_t>(b.strokes)));
        strokeFactor = 1.0f - (std::min)(delta, 8.0f) / 10.0f;
    }

    return jaccard * strokeFactor;
}

std::vector<SimilarKanji> mostSimilarKanji(const KanjiComponents &target, const std::vector<KanjiComponents> &pool,
                                           std::size_t limit, float minScore)
{
    std::vector<SimilarKanji> scored;
    for (const auto &candidate : pool)
    {
        const float score = kanjiSimilarity(target, candidate);
        if (score >= minScore)
        {
            scored.push_back(SimilarKanji{candidate.codepoint, score});
        }
    }

    std::stable_sort(scored.begin(), scored.end(),
                     [](const SimilarKanji &x, const SimilarKanji &y)
                     {
                         if (x.score != y.score) //-V550
                         {
                             return x.score > y.score;
                         }
                         // Deterministic output: ties broken by codepoint so
                         // two runs of the generator produce identical packs.
                         return x.codepoint < y.codepoint;
                     });

    if (scored.size() > limit)
    {
        scored.resize(limit);
    }
    return scored;
}

namespace
{
/// @p a minus @p b, as multisets.
std::vector<std::string> multisetMinus(std::vector<std::string> a, const std::vector<std::string> &b)
{
    for (const std::string &part : b)
    {
        if (const auto it = std::find(a.begin(), a.end(), part); it != a.end())
        {
            a.erase(it);
        }
    }
    return a;
}
} // namespace

LookAlikes &LookAlikes::shared()
{
    static LookAlikes pool;
    return pool;
}

bool LookAlikes::load(const std::string &corpusPath)
{
    const auto started = std::chrono::steady_clock::now();
    std::map<uint32_t, KanjiComponents> byCp;
    std::map<uint32_t, std::string> literals;
    std::map<uint32_t, int32_t> jlpt;
    try
    {
        SQLite::Database db(corpusPath, SQLite::OPEN_READONLY);
        // Decompositions: every group row of a kanji is one component.
        SQLite::Statement groups(db, "SELECT groupID, element FROM KanjiVG_group WHERE element != '';");
        while (groups.executeStep())
        {
            const std::string gid = groups.getColumn(0).getString();
            const auto cp = static_cast<uint32_t>(std::strtoul(gid.c_str(), nullptr, 16));
            if (cp == 0)
            {
                continue;
            }
            auto &entry = byCp[cp];
            entry.codepoint = cp;
            entry.parts.push_back(groups.getColumn(1).getString());
        }
        // Stroke counts, levels, and which characters KANJIDIC calls kanji:
        // KanjiVG also decomposes kana and punctuation.
        SQLite::Statement kanji(db, "SELECT cp_value, literal, stroke_count, jlpt FROM KanjiDict;");
        while (kanji.executeStep())
        {
            const auto cp = static_cast<uint32_t>(std::strtoul(kanji.getColumn(0).getString().c_str(), nullptr, 16));
            if (const auto it = byCp.find(cp); it != byCp.end())
            {
                it->second.strokes = static_cast<uint32_t>(kanji.getColumn(2).getInt());
                literals[cp] = kanji.getColumn(1).getString();
                jlpt[cp] = kanji.getColumn(3).isNull() ? 0 : kanji.getColumn(3).getInt();
            }
        }
    }
    catch (const std::exception &e)
    {
        LOG_INFO("LookAlikes: no pool: {}\n", e.what());
        return false;
    }

    std::vector<KanjiComponents> pool;
    pool.reserve(literals.size());
    for (auto &[cp, comps] : byCp)
    {
        const auto literal = literals.find(cp);
        if (literal == literals.end())
        {
            continue;
        }
        // The kanji itself is the whole, not a part: one instance goes.
        if (const auto self = std::find(comps.parts.begin(), comps.parts.end(), literal->second);
            self != comps.parts.end())
        {
            comps.parts.erase(self);
        }
        if (!comps.parts.empty())
        {
            pool.push_back(std::move(comps));
        }
    }

    std::lock_guard lock(mutex_);
    pool_ = std::move(pool);
    index_.clear();
    for (std::size_t i = 0; i < pool_.size(); ++i)
    {
        index_[pool_[i].codepoint] = i;
    }
    literals_ = std::move(literals);
    jlpt_ = std::move(jlpt);
    cache_.clear();
    loaded_ = !pool_.empty();
    LOG_INFO("LookAlikes: {} decomposed kanji in {} ms\n", pool_.size(),
             std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    return loaded_;
}

bool LookAlikes::ensureLoaded(const std::string &corpusPath)
{
    std::call_once(loadOnce_, [this, &corpusPath] { (void)load(corpusPath); });
    return loaded();
}

bool LookAlikes::loaded() const
{
    std::lock_guard lock(mutex_);
    return loaded_;
}

std::vector<LookAlike> LookAlikes::find(uint32_t codepoint, std::size_t limit)
{
    std::lock_guard lock(mutex_);
    if (const auto cached = cache_.find(codepoint); cached != cache_.end())
    {
        return cached->second;
    }
    std::vector<LookAlike> out;
    const auto at = index_.find(codepoint);
    if (at == index_.end())
    {
        return out;
    }
    const KanjiComponents &target = pool_[at->second];
    for (const SimilarKanji &match : mostSimilarKanji(target, pool_, limit))
    {
        const KanjiComponents &other = pool_[index_.at(match.codepoint)];
        LookAlike look;
        look.codepoint = match.codepoint;
        look.literal = literals_.count(match.codepoint) ? literals_.at(match.codepoint) : std::string();
        look.score = match.score;
        look.onlyInTarget = multisetMinus(target.parts, other.parts);
        look.onlyInThis = multisetMinus(other.parts, target.parts);
        out.push_back(std::move(look));
    }
    cache_[codepoint] = out;
    return out;
}

std::vector<KanjiComponents> LookAlikes::pool() const
{
    std::lock_guard lock(mutex_);
    return pool_;
}

int32_t LookAlikes::jlptLevel(uint32_t codepoint) const
{
    std::lock_guard lock(mutex_);
    const auto it = jlpt_.find(codepoint);
    return it == jlpt_.end() ? 0 : it->second;
}

std::string LookAlikes::literal(uint32_t codepoint) const
{
    std::lock_guard lock(mutex_);
    const auto it = literals_.find(codepoint);
    return it == literals_.end() ? std::string() : it->second;
}

} // namespace Nihongo
