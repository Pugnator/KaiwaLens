/**
 * @file kotoba_gairaigo.cc
 * @brief 外来語 → 和語 round generator (#364).
 */

#include "nihongo/kotoba_gairaigo.hpp"

#include <algorithm>
#include <random>
#include <set>

namespace Kotoba::Gairaigo
{
namespace
{
/// Do these two entries share any English sense? Used to keep defensible
/// answers out of the distractor slots.
bool sensesOverlap(const PoolEntry &a, const PoolEntry &b)
{
    for (const auto &g : a.sharedGlosses)
    {
        if (std::find(b.sharedGlosses.begin(), b.sharedGlosses.end(), g) != b.sharedGlosses.end())
        {
            return true;
        }
    }
    return false;
}
} // namespace

std::optional<Round> generateRound(const std::vector<PoolEntry> &pool, uint32_t seed, float minScore)
{
    if (pool.size() < 4)
    {
        return std::nullopt;
    }

    std::mt19937 rng(seed);

    // A few target attempts: a specific target can fail fairness (every
    // other entry shares a sense with it), and trying another target is
    // more honest than relaxing the rule.
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const PoolEntry &target = pool[rng() % pool.size()];
        if (target.katakana.empty() || target.native.empty() || target.sharedGlosses.empty())
        {
            continue;
        }

        std::vector<std::size_t> order(pool.size());
        for (std::size_t i = 0; i < order.size(); ++i)
        {
            order[i] = i;
        }
        std::shuffle(order.begin(), order.end(), rng);

        // The fair set, in shuffled order: distinct words that would not
        // also be a right answer for this prompt.
        std::vector<const PoolEntry *> fair;
        std::set<std::string> used{target.native};
        for (const std::size_t i : order)
        {
            const PoolEntry &candidate = pool[i];
            if (candidate.native.empty() || used.count(candidate.native) != 0)
            {
                continue; // never offer the same word twice
            }
            if (sensesOverlap(target, candidate))
            {
                continue; // fairness: it would also be a correct answer
            }
            used.insert(candidate.native);
            fair.push_back(&candidate);
        }
        if (fair.size() < 3)
        {
            continue;
        }

        // Spec 021 US3: lookalikes first. Rank the fair set by resemblance
        // to the RIGHT answer and offer those at or above the floor before
        // the shuffled rest. The floor keeps the ranking honest; the fill
        // keeps the mode dealable when nothing resembles the answer, which
        // for a loanword's native equivalent is the common case.
        std::vector<std::pair<float, const PoolEntry *>> alike;
        for (const PoolEntry *c : fair)
        {
            const float score = Nihongo::wordSimilarity(target.nativeFeatures, c->nativeFeatures);
            if (score >= minScore)
            {
                alike.emplace_back(score, c);
            }
        }
        std::stable_sort(alike.begin(), alike.end(),
                         [](const std::pair<float, const PoolEntry *> &a, const std::pair<float, const PoolEntry *> &b)
                         { return a.first > b.first; });

        std::vector<Choice> distractors;
        std::set<const PoolEntry *> taken;
        for (const auto &[score, c] : alike)
        {
            if (distractors.size() == 3)
            {
                break;
            }
            taken.insert(c);
            distractors.push_back(Choice{c->native, c->nativeReading});
        }
        for (const PoolEntry *c : fair)
        {
            if (distractors.size() == 3)
            {
                break;
            }
            if (taken.count(c) != 0)
            {
                continue;
            }
            distractors.push_back(Choice{c->native, c->nativeReading});
        }

        Round round;
        round.prompt = target.katakana;
        round.gloss = target.sharedGlosses.front();
        round.sourceLanguage = target.sourceLanguage;
        round.wasei = target.wasei;
        round.choices = std::move(distractors);
        round.choices.push_back(Choice{target.native, target.nativeReading});
        std::shuffle(round.choices.begin(), round.choices.end(), rng);
        for (std::size_t i = 0; i < round.choices.size(); ++i)
        {
            if (round.choices[i].native == target.native)
            {
                round.correctIndex = static_cast<int>(i);
            }
        }
        return round;
    }

    return std::nullopt;
}

} // namespace Kotoba::Gairaigo
