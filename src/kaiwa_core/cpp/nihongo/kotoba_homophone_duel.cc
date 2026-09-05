/**
 * @file kotoba_homophone_duel.cc
 * @brief Homophone Duel round generation (spec 021, US1).
 */
#include "nihongo/kotoba_homophone_duel.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <random>

namespace Kotoba::HomophoneDuel
{
namespace
{
std::string lower(std::string s)
{
    for (auto &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

/// Is a member's level inside the band's window around the learner?
/// JLPT numbers run 5 (easiest) to 1; "at or below the learner's level"
/// therefore means a level number >= the learner's.
bool inWindow(const Member &m, Band band, int learnerLevel)
{
    switch (band)
    {
    case Band::Easy:
        return m.level != 0 && m.level >= learnerLevel;
    case Band::Normal:
        return m.level != 0 && std::abs(m.level - learnerLevel) <= 1;
    case Band::Hard:
        return true;
    }
    return true;
}

const std::string &firstGloss(const Member &m)
{
    static const std::string kEmpty;
    return m.glosses.empty() ? kEmpty : m.glosses.front();
}
} // namespace

bool satisfiesPrompt(const Member &m, const std::string &gloss)
{
    const std::string want = lower(gloss);
    return std::any_of(m.glosses.begin(), m.glosses.end(), [&](const std::string &g) { return lower(g) == want; });
}

std::optional<Round> generateRound(const std::vector<Group> &pool, uint32_t seed, Band band, int learnerLevel)
{
    if (pool.empty())
    {
        return std::nullopt;
    }
    std::mt19937 rng(seed);

    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const Group &group = pool[rng() % pool.size()];

        // Members this band may show at all.
        std::vector<const Member *> window;
        for (const auto &m : group.members)
        {
            if (m.entryId != 0 && !m.surface.empty() && inWindow(m, band, learnerLevel))
            {
                window.push_back(&m);
            }
        }
        if (window.size() < 2)
        {
            continue;
        }

        // Targets in a deterministic but seed-dependent order.
        std::vector<const Member *> targets;
        for (const Member *m : window)
        {
            if (m->targetEligible && !m->glosses.empty())
            {
                targets.push_back(m);
            }
        }
        std::shuffle(targets.begin(), targets.end(), rng);

        for (const Member *target : targets)
        {
            // A gloss no other member in the window carries: the fairness rule.
            const std::string *gloss = nullptr;
            for (const auto &g : target->glosses)
            {
                const bool shared = std::any_of(window.begin(), window.end(),
                                                [&](const Member *o) { return o != target && satisfiesPrompt(*o, g); });
                if (!shared)
                {
                    gloss = &g;
                    break;
                }
            }
            if (gloss == nullptr)
            {
                continue; // every gloss is shared; try the next target
            }

            std::vector<const Member *> rivals;
            for (const Member *o : window)
            {
                if (o != target)
                {
                    rivals.push_back(o);
                }
            }
            // Closest level first, then the more common word: the rival the
            // learner is likeliest to actually confuse with the target.
            std::stable_sort(rivals.begin(), rivals.end(),
                             [&](const Member *a, const Member *b)
                             {
                                 const int da = std::abs(a->level - learnerLevel);
                                 const int db = std::abs(b->level - learnerLevel);
                                 if (da != db)
                                 {
                                     return da < db;
                                 }
                                 return a->commonness > b->commonness;
                             });
            if (rivals.size() > 3)
            {
                rivals.resize(3);
            }

            Round round;
            round.seed = seed;
            round.reading = group.reading;
            round.gloss = *gloss;
            round.targetEntryId = target->entryId;
            round.choices.push_back(Choice{target->entryId, target->surface, target->reading, firstGloss(*target)});
            for (const Member *r : rivals)
            {
                round.choices.push_back(Choice{r->entryId, r->surface, r->reading, firstGloss(*r)});
            }
            std::shuffle(round.choices.begin(), round.choices.end(), rng);
            for (std::size_t i = 0; i < round.choices.size(); ++i)
            {
                if (round.choices[i].entryId == target->entryId)
                {
                    round.correctIndex = static_cast<int>(i);
                }
            }
            return round;
        }
    }
    return std::nullopt;
}
} // namespace Kotoba::HomophoneDuel
