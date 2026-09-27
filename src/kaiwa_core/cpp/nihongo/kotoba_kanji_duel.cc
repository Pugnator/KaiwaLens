/**
 * @file kotoba_kanji_duel.cc
 * @brief Kanji Duel round generator (#350).
 */

#include "nihongo/kotoba_kanji_duel.hpp"

#include <algorithm>
#include <cctype>
#include <random>

namespace Kotoba::KanjiDuel
{
namespace
{
/// Case-insensitive equality for meaning strings: KANJIDIC glosses are
/// lowercase by convention but "End" vs "end" must still collide.
bool meaningEquals(const std::string &a, const std::string &b)
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
        {
            return false;
        }
    }
    return true;
}

/// Does @p entry itself satisfy the prompt? Such an entry may be the target
/// but never a distractor.
bool satisfiesPrompt(const PoolEntry &entry, PromptKind kind, const std::string &prompt)
{
    if (kind == PromptKind::Meaning)
    {
        return std::any_of(entry.meanings.begin(), entry.meanings.end(),
                           [&](const std::string &m) { return meaningEquals(m, prompt); });
    }
    // Readings compare exactly as stored — KANJIDIC's okurigana dots included,
    // so た.べる (verb stem) and たべ (a name reading) stay distinct.
    return std::find(entry.kun.begin(), entry.kun.end(), prompt) != entry.kun.end() ||
           std::find(entry.on.begin(), entry.on.end(), prompt) != entry.on.end();
}
} // namespace

std::optional<Round> generateRound(const std::vector<PoolEntry> &pool, uint32_t seed, Difficulty band,
                                   std::optional<PromptKind> forcedKind)
{
    if (pool.size() < 4)
    {
        return std::nullopt;
    }

    std::mt19937 rng(seed);

    // Entries able to BE a target: decomposed (else similarity has no
    // evidence and every distractor would be a stroke-count guess) and
    // carrying at least one prompt.
    std::vector<std::size_t> targetable;
    for (std::size_t i = 0; i < pool.size(); ++i)
    {
        const auto &e = pool[i];
        if (!e.targetEligible)
        {
            continue; // distractor-only (curriculum scoping, #353)
        }
        if (e.components.parts.empty())
        {
            continue;
        }
        const bool hasMeaning = !e.meanings.empty();
        const bool hasReading = !e.kun.empty() || !e.on.empty();
        if (forcedKind == PromptKind::Meaning   ? hasMeaning
            : forcedKind == PromptKind::Reading ? hasReading
                                                : (hasMeaning || hasReading))
        {
            targetable.push_back(i);
        }
    }
    if (targetable.empty())
    {
        return std::nullopt;
    }

    // A few target attempts: a specific target/prompt can fail fairness so
    // thoroughly (every neighbour shares its meaning) that trying another
    // target is more honest than relaxing the rules.
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const auto &target = pool[targetable[rng() % targetable.size()]];

        // Prompt kind: the player's choice when forced, otherwise from
        // what the target actually has.
        PromptKind kind;
        if (forcedKind)
        {
            kind = *forcedKind; // targetable already guarantees the data
        }
        else
        {
            std::vector<PromptKind> kinds;
            if (!target.meanings.empty())
            {
                kinds.push_back(PromptKind::Meaning);
            }
            if (!target.kun.empty() || !target.on.empty())
            {
                kinds.push_back(PromptKind::Reading);
            }
            kind = kinds[rng() % kinds.size()]; //-V609
        }

        std::string prompt;
        if (kind == PromptKind::Meaning)
        {
            prompt = target.meanings[rng() % target.meanings.size()];
        }
        else
        {
            std::vector<std::string> readings = target.kun;
            readings.insert(readings.end(), target.on.begin(), target.on.end());
            prompt = readings[rng() % readings.size()];
        }

        // Scored lookalikes, banded.
        std::vector<Nihongo::KanjiComponents> componentPool;
        componentPool.reserve(pool.size());
        for (const auto &e : pool)
        {
            componentPool.push_back(e.components);
        }
        const auto neighbours = Nihongo::mostSimilarKanji(target.components, componentPool, 16, band.minSimilarity);

        const auto entryByCp = [&](uint32_t cp) -> const PoolEntry *
        {
            for (const auto &e : pool)
            {
                if (e.codepoint == cp)
                {
                    return &e;
                }
            }
            return nullptr;
        };

        std::vector<Choice> distractors;
        for (const auto &n : neighbours)
        {
            if (distractors.size() == 3)
            {
                break;
            }
            if (n.score > band.maxSimilarity)
            {
                continue; // above the band: reserved for harder settings
            }
            const PoolEntry *e = entryByCp(n.codepoint);
            if (e == nullptr || satisfiesPrompt(*e, kind, prompt))
            {
                continue; // fairness: never two defensible answers
            }
            distractors.push_back(Choice{e->codepoint, e->literal, n.score});
        }

        // Backfill from same-stroke neighbours — deliberate, never random:
        // a kanji of the same visual bulk is still a plausible confusion
        // where a random one is a giveaway.
        if (distractors.size() < 3 && target.components.strokes > 0)
        {
            std::vector<const PoolEntry *> nearby;
            for (const auto &e : pool)
            {
                if (e.codepoint == target.codepoint || e.components.strokes == 0)
                {
                    continue;
                }
                const int delta = static_cast<int>(e.components.strokes) - static_cast<int>(target.components.strokes);
                if (delta < -1 || delta > 1)
                {
                    continue;
                }
                const bool used = std::any_of(distractors.begin(), distractors.end(),
                                              [&](const Choice &c) { return c.codepoint == e.codepoint; });
                if (used || satisfiesPrompt(e, kind, prompt))
                {
                    continue;
                }
                nearby.push_back(&e);
            }
            std::shuffle(nearby.begin(), nearby.end(), rng);
            for (const PoolEntry *e : nearby)
            {
                if (distractors.size() == 3)
                {
                    break;
                }
                distractors.push_back(Choice{e->codepoint, e->literal, 0.0f});
            }
        }

        if (distractors.size() < 3)
        {
            continue; // this target cannot make an honest round; try another
        }

        Round round;
        round.targetCp = target.codepoint;
        round.targetLiteral = target.literal;
        round.kind = kind;
        round.prompt = prompt;
        round.choices = std::move(distractors);
        round.choices.push_back(Choice{target.codepoint, target.literal, 0.0f});
        std::shuffle(round.choices.begin(), round.choices.end(), rng);
        for (std::size_t i = 0; i < round.choices.size(); ++i)
        {
            if (round.choices[i].codepoint == target.codepoint)
            {
                round.correctIndex = static_cast<int>(i);
            }
        }
        return round;
    }

    return std::nullopt;
}

} // namespace Kotoba::KanjiDuel
