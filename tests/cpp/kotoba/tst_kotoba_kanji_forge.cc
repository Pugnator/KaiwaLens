/**
 * @file tst_kotoba_kanji_forge.cc
 * @brief Kanji Forge round generation (issue #352).
 *
 * Pure generator over synthetic pools. The shapes mirror real KanjiVG
 * placements: 語 = 言(left)+吾(right), 品 = 口(top)+口(left)+口(right), and
 * the 悟 rival documents why swap-fairness exists.
 */

#include <gtest/gtest.h>

#include "nihongo/kotoba_kanji_forge.hpp"

#include <algorithm>
#include <map>

namespace
{
using Kotoba::KanjiDuel::PromptKind;
using Kotoba::KanjiForge::ForgeEntry;
using Kotoba::KanjiForge::generateRound;
using Kotoba::KanjiForge::PlacedPart;
using Kotoba::KanjiForge::Round;
using Kotoba::KanjiForge::selectionIsCorrect;

ForgeEntry entry(uint32_t cp, std::string literal, std::vector<PlacedPart> placed, std::vector<std::string> fullParts,
                 uint32_t strokes, std::vector<std::string> meanings, std::vector<std::string> kun = {},
                 std::vector<std::string> on = {})
{
    ForgeEntry e;
    e.base.codepoint = cp;
    e.base.literal = std::move(literal);
    e.base.components.codepoint = cp;
    e.base.components.parts = std::move(fullParts);
    e.base.components.strokes = strokes;
    e.base.meanings = std::move(meanings);
    e.base.kun = std::move(kun);
    e.base.on = std::move(on);
    e.placed = std::move(placed);
    return e;
}

PlacedPart part(std::string element, std::string position)
{
    PlacedPart p;
    p.element = std::move(element);
    p.position = std::move(position);
    p.codepoint = 0x4E00; // any drawable stand-in; the generator only reads it
    return p;
}

std::vector<ForgeEntry> forgePool()
{
    return {
        entry(0x8A9E, "語", {part("言", "left"), part("吾", "right")}, {"言", "口", "吾", "五", "二", "口"}, 14,
              {"language", "word"}, {"かた.る"}, {"ゴ"}),
        entry(0x609F, "悟", {part("忄", "left"), part("吾", "right")}, {"忄", "吾", "五", "口"}, 10, {"enlightenment"},
              {"さと.る"}, {"ゴ"}),
        entry(0x54C1, "品", {part("口", "top"), part("口", "left"), part("口", "right")}, {"口", "口", "口"}, 9,
              {"goods", "article"}, {"しな"}, {"ヒン"}),
        entry(0x8A71, "話", {part("言", "left"), part("舌", "right")}, {"言", "舌", "千", "口"}, 13, {"talk", "story"},
              {"はな.す"}, {"ワ"}),
        entry(0x6797, "林", {part("木", "left"), part("木", "right")}, {"木", "木"}, 8, {"grove"}, {"はやし"},
              {"リン"}),
        entry(0x68EE, "森", {part("木", "top"), part("木", "left"), part("木", "right")}, {"木", "木", "木"}, 12,
              {"forest"}, {"もり"}, {"シン"}),
    };
}

const Round *require(const std::optional<Round> &r)
{
    EXPECT_TRUE(r.has_value());
    return r ? &*r : nullptr;
}

std::vector<int> answerIndices(const Round &r)
{
    std::vector<int> idx;
    for (std::size_t i = 0; i < r.tray.size(); ++i)
    {
        if (r.tray[i].inAnswer)
        {
            idx.push_back(static_cast<int>(i));
        }
    }
    return idx;
}

TEST(KanjiForge, RoundHasAnswerPlusDistractors)
{
    const auto round = generateRound(forgePool(), 21);
    const Round *r = require(round);
    ASSERT_NE(r, nullptr);
    EXPECT_GE(r->answerSize, 2u); //-V522
    EXPECT_GT(r->tray.size(), r->answerSize) << "a tray that is only the answer is not a puzzle";
    EXPECT_FALSE(r->slotSummary.empty());
    EXPECT_EQ(static_cast<std::size_t>(
                  std::count_if(r->tray.begin(), r->tray.end(), [](const auto &p) { return p.inAnswer; })),
              r->answerSize);
}

TEST(KanjiForge, CorrectSelectionValidates)
{
    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round)
        {
            continue;
        }
        EXPECT_TRUE(selectionIsCorrect(*round, answerIndices(*round))) << "seed " << seed;
    }
}

TEST(KanjiForge, PartialSelectionFails)
{
    // 品 needs all three 口; two is wrong. Multiset semantics, the rule the
    // issue called out explicitly.
    for (uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round || round->answerSize < 3)
        {
            continue;
        }
        auto idx = answerIndices(*round);
        idx.pop_back();
        EXPECT_FALSE(selectionIsCorrect(*round, idx)) << "seed " << seed;
        return;
    }
    GTEST_SKIP() << "no 3-part round in 100 seeds";
}

TEST(KanjiForge, WrongPieceFails)
{
    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round)
        {
            continue;
        }
        auto idx = answerIndices(*round);
        // Swap one answer piece for the first distractor.
        for (std::size_t i = 0; i < round->tray.size(); ++i)
        {
            if (!round->tray[i].inAnswer)
            {
                idx.back() = static_cast<int>(i);
                break;
            }
        }
        EXPECT_FALSE(selectionIsCorrect(*round, idx)) << "seed " << seed;
    }
}

TEST(KanjiForge, DistractorNeverDuplicatesAnAnswerElement)
{
    // Two identical pieces where only one "counts" is a coin flip.
    for (uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round)
        {
            continue;
        }
        std::map<std::string, int> answerElems;
        for (const auto &p : round->tray)
        {
            if (p.inAnswer)
            {
                ++answerElems[p.element];
            }
        }
        for (const auto &p : round->tray)
        {
            if (!p.inAnswer)
            {
                EXPECT_EQ(answerElems.count(p.element), 0u)
                    << p.element << " offered as distractor while in the answer (seed " << seed << ")";
            }
        }
    }
}

TEST(KanjiForge, SwapFairness)
{
    // Target 語 (language) with 忄 offered: picking 忄+吾 builds 悟. That is a
    // DIFFERENT prompt (enlightenment), so 忄 is a fair distractor. But if 悟
    // also glossed "language", offering 忄 would create two right answers —
    // the generator must refuse it.
    auto pool = forgePool();
    pool[1].base.meanings = {"language"}; // 悟 now shares 語's prompt
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const auto round = generateRound(pool, seed, PromptKind::Meaning);
        if (!round || round->targetCp != 0x8A9E || round->prompt != "language")
        {
            continue;
        }
        for (const auto &p : round->tray)
        {
            EXPECT_NE(p.element, "忄") << "忄 offered against 語/language while 悟 also means language (seed " << seed
                                       << ")";
        }
    }
}

TEST(KanjiForge, DeterministicUnderSeed)
{
    const auto a = generateRound(forgePool(), 77);
    const auto b = generateRound(forgePool(), 77); //-V656
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    EXPECT_EQ(a->targetCp, b->targetCp);
    EXPECT_EQ(a->prompt, b->prompt);
    ASSERT_EQ(a->tray.size(), b->tray.size());
    for (std::size_t i = 0; i < a->tray.size(); ++i)
    {
        EXPECT_EQ(a->tray[i].element, b->tray[i].element);
    }
}

TEST(KanjiForge, ForcedKindHonoured)
{
    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        const auto m = generateRound(forgePool(), seed, PromptKind::Meaning);
        if (m)
        {
            EXPECT_EQ(m->kind, PromptKind::Meaning);
        }
        const auto r = generateRound(forgePool(), seed, PromptKind::Reading);
        if (r)
        {
            EXPECT_EQ(r->kind, PromptKind::Reading);
        }
    }
}
using Kotoba::KanjiForge::placementIsCorrect;

/// slot index -> tray index of the answer piece whose element matches
/// slotElements[slot], honouring multiplicity.
std::vector<int> correctPlacement(const Round &r)
{
    std::vector<int> assign(r.slots.size(), -1);
    std::vector<bool> used(r.tray.size(), false);
    for (std::size_t s = 0; s < r.slots.size(); ++s)
    {
        for (std::size_t t = 0; t < r.tray.size(); ++t)
        {
            if (!used[t] && r.tray[t].inAnswer && r.tray[t].element == r.slotElements[s])
            {
                assign[s] = static_cast<int>(t);
                used[t] = true;
                break;
            }
        }
    }
    return assign;
}

TEST(KanjiForgePlace, SlotsMirrorTheTargetStructure)
{
    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round)
        {
            continue;
        }
        EXPECT_EQ(round->slots.size(), round->answerSize) << "seed " << seed;
        EXPECT_EQ(round->slotElements.size(), round->answerSize) << "seed " << seed;
    }
}

TEST(KanjiForgePlace, CorrectAssignmentWins)
{
    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round)
        {
            continue;
        }
        EXPECT_TRUE(placementIsCorrect(*round, correctPlacement(*round))) << "seed " << seed;
    }
}

TEST(KanjiForgePlace, ReversedTwoPartAssignmentLoses)
{
    // 語 as 吾(left)+言(right) is the mistake Place mode exists to catch.
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round || round->answerSize != 2)
        {
            continue;
        }
        if (round->slotElements[0] == round->slotElements[1])
        {
            continue; // 林-style identical parts: reversal is legitimately fine
        }
        auto assign = correctPlacement(*round);
        std::swap(assign[0], assign[1]);
        EXPECT_FALSE(placementIsCorrect(*round, assign))
            << round->targetLiteral << " accepted reversed parts (seed " << seed << ")";
        return;
    }
    GTEST_SKIP() << "no two-distinct-part round in 200 seeds";
}

TEST(KanjiForgePlace, IdenticalPiecesPassInAnyPermutation)
{
    // 品: three 口 across top/left/right — any arrangement of the three
    // identical pieces is the same answer.
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round || round->targetCp != 0x54C1)
        {
            continue;
        }
        auto assign = correctPlacement(*round);
        std::swap(assign[0], assign[2]);
        EXPECT_TRUE(placementIsCorrect(*round, assign)) << "seed " << seed;
        return;
    }
    GTEST_SKIP() << "no 品 round in 200 seeds";
}

TEST(KanjiForgePlace, WrongPieceOrIncompleteLoses)
{
    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        const auto round = generateRound(forgePool(), seed);
        if (!round)
        {
            continue;
        }
        auto assign = correctPlacement(*round);
        // A distractor into slot 0.
        for (std::size_t t = 0; t < round->tray.size(); ++t)
        {
            if (!round->tray[t].inAnswer)
            {
                assign[0] = static_cast<int>(t);
                break;
            }
        }
        EXPECT_FALSE(placementIsCorrect(*round, assign)) << "seed " << seed;
        // Too few slots filled.
        auto shorter = correctPlacement(*round);
        shorter.pop_back();
        EXPECT_FALSE(placementIsCorrect(*round, shorter)) << "seed " << seed;
        // One piece in two slots.
        auto duplicated = correctPlacement(*round);
        duplicated[duplicated.size() - 1] = duplicated[0];
        EXPECT_FALSE(placementIsCorrect(*round, duplicated)) << "seed " << seed;
    }
}

} // anonymous namespace
