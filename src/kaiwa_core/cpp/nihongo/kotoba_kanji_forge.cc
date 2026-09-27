/**
 * @file kotoba_kanji_forge.cc
 * @brief Kanji Forge round generator (#352).
 */

#include "nihongo/kotoba_kanji_forge.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <random>
#include <set>

namespace Kotoba::KanjiForge
{
namespace
{
/// Element-name multiset of a placed-part list.
std::map<std::string, int> multisetOf(const std::vector<PlacedPart> &parts)
{
    std::map<std::string, int> m;
    for (const auto &p : parts)
    {
        ++m[p.element];
    }
    return m;
}

bool entrySatisfiesPrompt(const KanjiDuel::PoolEntry &e, KanjiDuel::PromptKind kind, const std::string &prompt)
{
    if (kind == KanjiDuel::PromptKind::Meaning)
    {
        return std::any_of(e.meanings.begin(), e.meanings.end(),
                           [&](const std::string &m)
                           {
                               if (m.size() != prompt.size())
                               {
                                   return false;
                               }
                               for (std::size_t i = 0; i < m.size(); ++i)
                               {
                                   if (std::tolower(static_cast<unsigned char>(m[i])) !=
                                       std::tolower(static_cast<unsigned char>(prompt[i])))
                                   {
                                       return false;
                                   }
                               }
                               return true;
                           });
    }
    return std::find(e.kun.begin(), e.kun.end(), prompt) != e.kun.end() ||
           std::find(e.on.begin(), e.on.end(), prompt) != e.on.end();
}

/// Would swapping any one answer part for @p element rebuild a different
/// pool kanji that also satisfies the prompt? The Pick-mode fairness rule:
/// with exact-multiset validation, that is the only way a wrong selection
/// can be defensibly right.
bool swapFormsRivalKanji(const std::map<std::string, int> &answer, const std::string &element,
                         const std::vector<ForgeEntry> &pool, uint32_t targetCp, KanjiDuel::PromptKind kind,
                         const std::string &prompt)
{
    for (const auto &[removed, count] : answer)
    {
        auto candidate = answer;
        if (--candidate[removed] == 0)
        {
            candidate.erase(removed);
        }
        ++candidate[element];

        for (const auto &rival : pool)
        {
            if (rival.base.codepoint == targetCp)
            {
                continue;
            }
            if (multisetOf(rival.placed) == candidate && entrySatisfiesPrompt(rival.base, kind, prompt))
            {
                return true;
            }
        }
    }
    return false;
}
} // namespace

bool selectionIsCorrect(const Round &round, const std::vector<int> &selectedIndices)
{
    std::map<std::string, int> chosen;
    for (const int idx : selectedIndices)
    {
        if (idx < 0 || idx >= static_cast<int>(round.tray.size()))
        {
            return false;
        }
        ++chosen[round.tray[static_cast<std::size_t>(idx)].element];
    }
    // Duplicate INDICES are a caller bug, not a near-miss.
    if (selectedIndices.size() !=
        static_cast<std::size_t>(std::set<int>(selectedIndices.begin(), selectedIndices.end()).size()))
    {
        return false;
    }

    std::map<std::string, int> answer;
    for (const auto &piece : round.tray)
    {
        if (piece.inAnswer)
        {
            ++answer[piece.element];
        }
    }
    return chosen == answer;
}

bool placementIsCorrect(const Round &round, const std::vector<int> &slotToTray)
{
    if (slotToTray.size() != round.slots.size() || round.slots.size() != round.slotElements.size())
    {
        return false;
    }
    if (std::set<int>(slotToTray.begin(), slotToTray.end()).size() != slotToTray.size())
    {
        return false; // one piece cannot sit in two slots
    }

    // Group by position: within one position the elements form a multiset,
    // so 品's interchangeable 口 pass in any permutation while 語's
    // left/right reversal fails.
    std::map<std::string, std::map<std::string, int>> expected;
    for (std::size_t i = 0; i < round.slots.size(); ++i)
    {
        ++expected[round.slots[i]][round.slotElements[i]];
    }
    std::map<std::string, std::map<std::string, int>> placed;
    for (std::size_t i = 0; i < slotToTray.size(); ++i)
    {
        const int idx = slotToTray[i];
        if (idx < 0 || idx >= static_cast<int>(round.tray.size()))
        {
            return false;
        }
        ++placed[round.slots[i]][round.tray[static_cast<std::size_t>(idx)].element];
    }
    return placed == expected;
}

std::optional<Round> generateRound(const std::vector<ForgeEntry> &pool, uint32_t seed,
                                   std::optional<KanjiDuel::PromptKind> forcedKind, std::size_t trayDistractors)
{
    if (pool.size() < 4)
    {
        return std::nullopt;
    }

    std::mt19937 rng(seed);

    std::vector<std::size_t> targetable;
    for (std::size_t i = 0; i < pool.size(); ++i)
    {
        const auto &e = pool[i];
        if (!e.base.targetEligible)
        {
            continue; // distractor/piece-donor only (curriculum scoping, #353)
        }
        if (e.placed.size() < 2)
        {
            continue; // nothing to assemble
        }
        const bool hasMeaning = !e.base.meanings.empty();
        const bool hasReading = !e.base.kun.empty() || !e.base.on.empty();
        if (forcedKind == KanjiDuel::PromptKind::Meaning   ? hasMeaning
            : forcedKind == KanjiDuel::PromptKind::Reading ? hasReading
                                                           : (hasMeaning || hasReading))
        {
            targetable.push_back(i);
        }
    }
    if (targetable.empty())
    {
        return std::nullopt;
    }

    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const auto &target = pool[targetable[rng() % targetable.size()]];

        KanjiDuel::PromptKind kind;
        if (forcedKind)
        {
            kind = *forcedKind;
        }
        else
        {
            std::vector<KanjiDuel::PromptKind> kinds;
            if (!target.base.meanings.empty())
            {
                kinds.push_back(KanjiDuel::PromptKind::Meaning);
            }
            if (!target.base.kun.empty() || !target.base.on.empty())
            {
                kinds.push_back(KanjiDuel::PromptKind::Reading);
            }
            kind = kinds[rng() % kinds.size()]; //-V609
        }

        std::string prompt;
        if (kind == KanjiDuel::PromptKind::Meaning)
        {
            prompt = target.base.meanings[rng() % target.base.meanings.size()];
        }
        else
        {
            std::vector<std::string> readings = target.base.kun;
            readings.insert(readings.end(), target.base.on.begin(), target.base.on.end());
            prompt = readings[rng() % readings.size()];
        }

        const auto answer = multisetOf(target.placed);

        // ── Distractor pieces: lookalikes' parts first ───────────────────
        std::vector<Nihongo::KanjiComponents> componentPool;
        componentPool.reserve(pool.size());
        for (const auto &e : pool)
        {
            componentPool.push_back(e.base.components);
        }
        const auto neighbours = Nihongo::mostSimilarKanji(target.base.components, componentPool, 16, 0.20f);

        std::vector<PlacedPart> candidates;
        const auto harvest = [&](const ForgeEntry &e)
        {
            for (const auto &part : e.placed)
            {
                candidates.push_back(part);
            }
        };
        for (const auto &n : neighbours)
        {
            for (const auto &e : pool)
            {
                if (e.base.codepoint == n.codepoint)
                {
                    harvest(e);
                    break;
                }
            }
        }
        // Top-up source: the rest of the pool in seeded order, so a sparse
        // neighbourhood still fills the tray deterministically.
        std::vector<std::size_t> rest(pool.size());
        for (std::size_t i = 0; i < rest.size(); ++i)
        {
            rest[i] = i;
        }
        std::shuffle(rest.begin(), rest.end(), rng);
        for (const std::size_t i : rest)
        {
            harvest(pool[i]);
        }

        std::vector<Piece> distractors;
        std::set<std::string> offered;
        for (const auto &cand : candidates)
        {
            if (distractors.size() == trayDistractors)
            {
                break;
            }
            if (answer.count(cand.element) != 0 || offered.count(cand.element) != 0)
            {
                continue; // identical to an answer piece, or already offered
            }
            if (cand.codepoint == 0 || cand.codepoint == target.base.codepoint)
            {
                continue;
            }
            if (swapFormsRivalKanji(answer, cand.element, pool, target.base.codepoint, kind, prompt))
            {
                continue; // fairness: one defensible selection only
            }
            offered.insert(cand.element);
            distractors.push_back(Piece{cand.element, cand.codepoint, false});
        }

        if (distractors.size() < 2)
        {
            continue; // a tray that is mostly the answer is not a puzzle
        }

        Round round;
        round.targetCp = target.base.codepoint;
        round.targetLiteral = target.base.literal;
        round.kind = kind;
        round.prompt = prompt;
        round.answerSize = target.placed.size();
        for (std::size_t i = 0; i < target.placed.size(); ++i)
        {
            if (i > 0)
            {
                round.slotSummary += " + ";
            }
            const std::string pos = target.placed[i].position.empty() ? "?" : target.placed[i].position;
            round.slotSummary += pos;
            round.slots.push_back(pos);
            round.slotElements.push_back(target.placed[i].element);
            round.tray.push_back(Piece{target.placed[i].element, target.placed[i].codepoint, true});
        }
        round.tray.insert(round.tray.end(), distractors.begin(), distractors.end());
        std::shuffle(round.tray.begin(), round.tray.end(), rng);
        return round;
    }

    return std::nullopt;
}

} // namespace Kotoba::KanjiForge
