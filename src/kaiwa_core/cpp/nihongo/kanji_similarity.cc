/**
 * @file kanji_similarity.cc
 * @brief Component-overlap similarity between kanji (#176).
 */

#include "nihongo/kanji_similarity.hpp"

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
    std::map<std::string, int> countA;
    for (const auto &p : a.parts)
    {
        ++countA[p];
    }
    std::map<std::string, int> countB;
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
        const auto delta = static_cast<float>(std::abs(static_cast<int>(a.strokes) - static_cast<int>(b.strokes)));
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

} // namespace Nihongo
