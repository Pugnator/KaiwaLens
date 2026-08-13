/**
 * @file kotoba_kanji_forge.hpp
 * @brief Kanji Forge round generation (#352).
 *
 * The assembly game: a meaning or reading prompts a tray of stroke-drawn
 * component pieces, and the player picks the set that builds the target —
 * 言 + 吾 for 語, three 口 for 品. Production beats recognition: choosing
 * 言+吾 over 言+五+口 forces the structural knowledge that separates
 * 語/悟/晤, which is the similarity engine's whole thesis turned into an
 * input method.
 *
 * Assembly units are KanjiVG's POSITIONED constituents — the immediate
 * layout parts (left/right, top/bottom, enclosure), not the flattened
 * component tree the similarity scoring uses. The corpus stores the group
 * hierarchy flat, so position is the one reliable marker of "immediate":
 * 6,089 kanji carry two or more positioned parts, and kanji whose top split
 * is unpositioned (食) are excluded as targets rather than guessed at.
 *
 * Pure half of the Crossword/Duel pattern: plain data in, a Round out,
 * deterministic under a seed, no DB, no UI.
 */

#pragma once

#include "kaiwa_api.hpp"
#include "nihongo/kotoba_kanji_duel.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba::KanjiForge
{

/// One positioned constituent of a kanji, as KanjiVG places it.
struct PlacedPart
{
    std::string element;    ///< The part, as text (言, 口, 忄 …).
    std::string position;   ///< left / right / top / bottom / tare / kamae / nyo…
    uint32_t codepoint = 0; ///< First codepoint of element, for the stroke widget.
};

/// A Forge pool entry: the duel entry (prompts + full-tree components for
/// similarity) plus the positioned assembly parts.
struct ForgeEntry
{
    KanjiDuel::PoolEntry base;
    std::vector<PlacedPart> placed; ///< >= 2 for a usable target.
};

/// One tray piece the player can pick.
struct Piece
{
    std::string element;
    uint32_t codepoint = 0;
    bool inAnswer = false; ///< True for the target's own parts.
};

struct Round
{
    uint32_t targetCp = 0;
    std::string targetLiteral;
    KanjiDuel::PromptKind kind = KanjiDuel::PromptKind::Meaning;
    std::string prompt;
    /// Human-readable slot layout, e.g. "left + right" or "top + left +
    /// right" — the shape of the answer, shown as the structural hint.
    std::string slotSummary;
    /// The pieces on offer, shuffled. The answer's parts appear with
    /// correct multiplicity (品 puts three 口 in the tray).
    std::vector<Piece> tray;
    /// How many pieces the answer needs (= count of inAnswer pieces).
    std::size_t answerSize = 0;

    /// Place mode (#352): the layout slots in canonical order, parallel to
    /// slotElements. For 語: slots = {left, right}, slotElements = {言, 吾}.
    /// The UI shows slots (the structural skeleton); slotElements is the
    /// answer key and must never be displayed during play.
    std::vector<std::string> slots;
    std::vector<std::string> slotElements;
};

/**
 * @brief Validate a selection of tray indices against the round's answer.
 *
 * Multiset semantics: 品 needs exactly its three 口 pieces; two is wrong,
 * and a duplicate element offered as a distractor never exists (pieces with
 * an element already in the answer are indistinguishable, so the generator
 * refuses to offer them — see generateRound).
 */
KAIWA_API bool selectionIsCorrect(const Round &round, const std::vector<int> &selectedIndices);

/**
 * @brief Validate a Place-mode assignment: @p slotToTray[i] is the tray
 *        index placed into slot i (every slot must be filled, indices
 *        distinct).
 *
 * Grouped-by-position multiset semantics: 語 as 言(left)+吾(right) is
 * correct and 吾(left)+言(right) is WRONG — that reversal is the mistake
 * Place mode exists to catch. But 品's three identical 口 across
 * top/left/right pass in any permutation, because indistinguishable pieces
 * in interchangeable slots are not a distinction a learner can be quizzed
 * on.
 */
KAIWA_API bool placementIsCorrect(const Round &round, const std::vector<int> &slotToTray);

/**
 * @brief Build one Forge round from @p pool, deterministically under @p seed.
 *
 * Rules:
 *  - Targets need >= 2 positioned parts (an atomic kanji has nothing to
 *    assemble) and at least one prompt of the requested kind.
 *  - Distractor pieces are harvested from the target's #176 lookalikes'
 *    own positioned parts — plausible by construction — topped up from
 *    other pool kanji in seeded order, never uniform-random.
 *  - A distractor's element may not already be in the answer: two identical
 *    pieces where only one "counts" is a coin flip, not a question.
 *  - SWAP FAIRNESS: replacing any single answer part with the distractor
 *    must not form another pool kanji that satisfies the same prompt —
 *    otherwise two selections are defensibly correct.
 *
 * @param trayDistractors How many wrong pieces to offer (tray size =
 *        answer size + this). Fewer are offered when fairness filters the
 *        candidates dry; a round is refused below 2.
 */
KAIWA_API std::optional<Round> generateRound(const std::vector<ForgeEntry> &pool, uint32_t seed,
                                             std::optional<KanjiDuel::PromptKind> forcedKind = std::nullopt,
                                             std::size_t trayDistractors = 4);

} // namespace Kotoba::KanjiForge
