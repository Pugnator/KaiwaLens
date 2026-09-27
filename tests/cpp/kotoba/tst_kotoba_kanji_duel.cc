/**
 * @file tst_kotoba_kanji_duel.cc
 * @brief Kanji Duel round generation (issue #350).
 *
 * Pure generator over synthetic pools — no corpus, no UI. The decompositions
 * mirror real KanjiVG shapes (太/犬 as the archetypal confusion pair, 未/末
 * as the shared-meaning fairness case) so the tests document why each rule
 * exists, not just that it runs.
 */

#include <gtest/gtest.h>

#include "nihongo/kotoba_kanji_duel.hpp"

#include <algorithm> // std::any_of — transitive on libstdc++, not on MSVC's STL
#include <set>

namespace
{
using Kotoba::KanjiDuel::Difficulty;
using Kotoba::KanjiDuel::generateRound;
using Kotoba::KanjiDuel::PoolEntry;
using Kotoba::KanjiDuel::PromptKind;

PoolEntry entry(uint32_t cp, std::string literal, std::vector<std::string> parts, uint32_t strokes,
                std::vector<std::string> meanings, std::vector<std::string> kun = {}, std::vector<std::string> on = {})
{
    PoolEntry e;
    e.codepoint = cp;
    e.literal = std::move(literal);
    e.components.codepoint = cp;
    e.components.parts = std::move(parts);
    e.components.strokes = strokes;
    e.meanings = std::move(meanings);
    e.kun = std::move(kun);
    e.on = std::move(on);
    return e;
}

/// 太/犬 share their full decomposition; 弋/瓦 are weak neighbours; 大 is
/// atomic (undecomposed) and must never be a target.
std::vector<PoolEntry> archetypePool()
{
    return {
        entry(0x592A, "太", {"大", "丶"}, 4, {"fat", "thick"}, {"ふと.い"}, {"タイ"}),
        entry(0x72AC, "犬", {"大", "丶"}, 4, {"dog"}, {"いぬ"}, {"ケン"}),
        entry(0x5F0B, "弋", {"一", "丶"}, 3, {"ceremony"}, {}, {"ヨク"}),
        entry(0x74E6, "瓦", {"一", "丶"}, 5, {"tile"}, {"かわら"}, {"ガ"}),
        entry(0x5927, "大", {}, 3, {"big"}, {"おお.きい"}, {"ダイ"}),
        entry(0x672A, "未", {"木", "一"}, 5, {"not yet", "end"}, {"いま.だ"}, {"ミ"}),
        entry(0x672B, "末", {"木", "一"}, 5, {"end", "tip"}, {"すえ"}, {"マツ"}),
        entry(0x6728, "木", {"十", "八"}, 4, {"tree"}, {"き"}, {"モク"}),
    };
}

TEST(KanjiDuel, ProducesAFourChoiceRoundWithTheTargetOnce)
{
    const auto round = generateRound(archetypePool(), 42);
    ASSERT_TRUE(round.has_value());
    EXPECT_EQ(round->choices.size(), 4u);

    std::set<uint32_t> cps;
    int targetCount = 0;
    for (const auto &c : round->choices)
    {
        cps.insert(c.codepoint);
        if (c.codepoint == round->targetCp)
        {
            ++targetCount;
        }
    }
    EXPECT_EQ(cps.size(), 4u) << "choices must be distinct";
    EXPECT_EQ(targetCount, 1) << "the target appears exactly once";
    ASSERT_GE(round->correctIndex, 0);
    EXPECT_EQ(round->choices[static_cast<std::size_t>(round->correctIndex)].codepoint, round->targetCp);
    EXPECT_FALSE(round->prompt.empty());
}

TEST(KanjiDuel, SameSeedSameRound)
{
    const auto a = generateRound(archetypePool(), 1234);
    const auto b = generateRound(archetypePool(), 1234); //-V656
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    EXPECT_EQ(a->targetCp, b->targetCp);
    EXPECT_EQ(a->prompt, b->prompt);
    ASSERT_EQ(a->choices.size(), b->choices.size());
    for (std::size_t i = 0; i < a->choices.size(); ++i)
    {
        EXPECT_EQ(a->choices[i].codepoint, b->choices[i].codepoint);
    }
}

TEST(KanjiDuel, NoDistractorSatisfiesThePrompt)
{
    // 未 and 末 both gloss as "end" — the fairness case the rule exists for.
    // Whatever target and prompt come up, across many seeds, no wrong answer
    // may itself be a right answer.
    const auto pool = archetypePool();
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const auto round = generateRound(pool, seed);
        if (!round)
        {
            continue;
        }
        for (const auto &choice : round->choices)
        {
            if (choice.codepoint == round->targetCp)
            {
                continue;
            }
            const auto it = std::find_if(pool.begin(), pool.end(),
                                         [&](const PoolEntry &e) { return e.codepoint == choice.codepoint; });
            ASSERT_NE(it, pool.end());
            if (round->kind == PromptKind::Meaning)
            {
                for (const auto &m : it->meanings)
                {
                    EXPECT_NE(m, round->prompt) << it->literal << " shares the prompted meaning with "
                                                << round->targetLiteral << " (seed " << seed << ")";
                }
            }
            else
            {
                for (const auto &r : it->kun)
                {
                    EXPECT_NE(r, round->prompt) << "seed " << seed;
                }
                for (const auto &r : it->on)
                {
                    EXPECT_NE(r, round->prompt) << "seed " << seed;
                }
            }
        }
    }
}

TEST(KanjiDuel, AtomicKanjiIsNeverATarget)
{
    // 大 has no decomposition: similarity has no evidence about it, so it may
    // serve as a distractor but never as the thing being asked.
    for (uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto round = generateRound(archetypePool(), seed);
        if (round)
        {
            EXPECT_NE(round->targetCp, 0x5927u) << "seed " << seed;
        }
    }
}

TEST(KanjiDuel, LookalikeOutranksStrokeBackfill)
{
    // When 太 is the target, 犬 (full component overlap) must be among the
    // distractors — that pairing is the game's entire reason to exist.
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const auto round = generateRound(archetypePool(), seed);
        if (!round || round->targetCp != 0x592A)
        {
            continue;
        }
        const bool inuPresent = std::any_of(round->choices.begin(), round->choices.end(),
                                            [](const auto &c) { return c.codepoint == 0x72AC; });
        EXPECT_TRUE(inuPresent) << "犬 missing from 太's round (seed " << seed << ")";
        return; // one 太 round is enough
    }
    GTEST_SKIP() << "no 太 round in 200 seeds";
}

TEST(KanjiDuel, TooSmallAPoolRefuses)
{
    std::vector<PoolEntry> tiny = {archetypePool()[0], archetypePool()[1], archetypePool()[2]};
    EXPECT_FALSE(generateRound(tiny, 7).has_value());
}

TEST(KanjiDuel, MeaningFairnessIsCaseInsensitive)
{
    auto pool = archetypePool();
    pool[6].meanings = {"End"}; // 末 capitalised: must still collide with 未's "end"
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const auto round = generateRound(pool, seed);
        if (!round || round->kind != PromptKind::Meaning || round->prompt != "end")
        {
            continue;
        }
        for (const auto &c : round->choices)
        {
            EXPECT_NE(c.codepoint, 0x672Bu) << "末 (End) offered against prompt 'end' (seed " << seed << ")";
        }
    }
}
TEST(KanjiDuel, ForcedKindIsHonouredAcrossSeeds)
{
    for (uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto m = generateRound(archetypePool(), seed, Kotoba::KanjiDuel::kNormal, PromptKind::Meaning);
        if (m)
        {
            EXPECT_EQ(m->kind, PromptKind::Meaning) << "seed " << seed;
        }
        const auto r = generateRound(archetypePool(), seed, Kotoba::KanjiDuel::kNormal, PromptKind::Reading);
        if (r)
        {
            EXPECT_EQ(r->kind, PromptKind::Reading) << "seed " << seed;
        }
    }
}

TEST(KanjiDuel, ForcedReadingSkipsTargetsWithoutReadings)
{
    // 弋 has on-yomi only, fine; but an entry with NO readings at all must
    // never be the target of a reading round.
    auto pool = archetypePool();
    pool[0].kun.clear();
    pool[0].on.clear(); // 太 now has meanings only
    for (uint32_t seed = 0; seed < 100; ++seed)
    {
        const auto r = generateRound(pool, seed, Kotoba::KanjiDuel::kNormal, PromptKind::Reading);
        if (r)
        {
            EXPECT_NE(r->targetCp, 0x592Au) << "seed " << seed;
        }
    }
}

} // anonymous namespace
