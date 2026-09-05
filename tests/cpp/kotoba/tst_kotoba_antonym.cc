/**
 * @file tst_kotoba_antonym.cc
 * @brief The reference-cell parser (T004) and the Antonym round (T028).
 *
 * Synthetic data only. Without kotoba_antonym.cc nothing here links; without
 * the fairness rules inside generateRound the assertions below fail.
 */
#include "nihongo/kotoba_antonym.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <unordered_set>

using namespace Kotoba::Antonym;

// ── Parser ──────────────────────────────────────────────────────────────

TEST(AntonymParser, WordWithSenseIndex)
{
    const auto refs = parseReferenceCell("\xE3\x82\xA4\xE3\x83\xB3\xE3\x83\x8A\xE3\x83\xBC\xE3\x83\xBB"
                                         "1"); // インナー・1
    ASSERT_EQ(refs.size(), 1u);
    EXPECT_EQ(refs[0].word, "\xE3\x82\xA4\xE3\x83\xB3\xE3\x83\x8A\xE3\x83\xBC");
    ASSERT_TRUE(refs[0].sense.has_value());
    EXPECT_EQ(*refs[0].sense, 1);
}

TEST(AntonymParser, WordWithoutSense)
{
    const auto refs = parseReferenceCell("\xE3\x83\x80\xE3\x82\xA6\xE3\x83\xB3"); // ダウン
    ASSERT_EQ(refs.size(), 1u);
    EXPECT_EQ(refs[0].word, "\xE3\x83\x80\xE3\x82\xA6\xE3\x83\xB3");
    EXPECT_FALSE(refs[0].sense.has_value());
}

TEST(AntonymParser, NewlineJoinedCellYieldsEach)
{
    const auto refs = parseReferenceCell("\xE5\x96\x84\n\xE6\x82\xAA\xE3\x83\xBB"
                                         "2"); // 善 \n 悪・2
    ASSERT_EQ(refs.size(), 2u);
    EXPECT_EQ(refs[0].word, "\xE5\x96\x84");
    EXPECT_FALSE(refs[0].sense.has_value());
    EXPECT_EQ(refs[1].word, "\xE6\x82\xAA");
    EXPECT_EQ(refs[1].sense.value_or(0), 2);
}

TEST(AntonymParser, EmptyCellIsEmpty)
{
    EXPECT_TRUE(parseReferenceCell("").empty());
    EXPECT_TRUE(parseReferenceCell("\n").empty());
}

// ── Round ───────────────────────────────────────────────────────────────

namespace
{
Word mk(uint32_t id, const char *surface, const char *reading, std::vector<std::string> glosses,
        Nihongo::WordKind kind = Nihongo::KindAdjective, int level = 5)
{
    Word w;
    w.entryId = id;
    w.surface = surface;
    w.reading = reading;
    w.glosses = std::move(glosses);
    w.kinds.set(kind);
    w.level = level;
    w.commonness = 10;
    return w;
}

// 安全 ↔ 危険, with candidate pool of same-kind words.
struct Fixture
{
    Word safe = mk(1, "\xE5\xAE\x89\xE5\x85\xA8", "\xE3\x81\x82\xE3\x82\x93\xE3\x81\x9C\xE3\x82\x93", {"safety"});
    Word danger = mk(2, "\xE5\x8D\xB1\xE9\x99\xBA", "\xE3\x81\x8D\xE3\x81\x91\xE3\x82\x93", {"danger"});
    Word peace = mk(3, "\xE5\xB9\xB3\xE5\x92\x8C", "\xE3\x81\xB8\xE3\x81\x84\xE3\x82\x8F", {"peace"});
    Word quiet = mk(4, "\xE9\x9D\x99\xE3\x81\x8B", "\xE3\x81\x97\xE3\x81\x9A\xE3\x81\x8B", {"quiet"});
    Word risky = mk(5, "\xE5\x8D\xB1\xE3\x81\xAA\xE3\x81\x84", "\xE3\x81\x82\xE3\x81\xB6\xE3\x81\xAA\xE3\x81\x84",
                    {"danger"}); // shares the gloss
    Word run = mk(6, "\xE8\xB5\xB0\xE3\x82\x8B", "\xE3\x81\xAF\xE3\x81\x97\xE3\x82\x8B", {"run"},
                  Nihongo::KindVerb); // wrong kind

    std::vector<Pair> pool{Pair{safe, std::nullopt, danger, std::nullopt}};
    std::vector<Word> candidates{safe, danger, peace, quiet, risky, run};
};
} // namespace

TEST(AntonymRound, RecordedAntonymAppearsExactlyOnce)
{
    Fixture f;
    const auto r = generateRound(f.pool, f.candidates, 7, 0.0f, 1.0f, nullptr);
    ASSERT_TRUE(r.has_value());
    const auto n = std::count_if(r->choices.begin(), r->choices.end(), [](const Choice &c) { return c.entryId == 2; });
    EXPECT_EQ(n, 1);
    EXPECT_EQ(r->choices[static_cast<std::size_t>(r->correctIndex)].entryId, 2u);
    EXPECT_EQ(r->prompt, f.safe.surface);
}

TEST(AntonymRound, GlossSharersAndWrongKindsAreNeverWrongAnswers)
{
    Fixture f;
    const auto r = generateRound(f.pool, f.candidates, 7, 0.0f, 1.0f, nullptr);
    ASSERT_TRUE(r.has_value());
    for (const auto &c : r->choices)
    {
        EXPECT_NE(c.entryId, 5u) << "危ない carries the answer's gloss 'danger'";
        EXPECT_NE(c.entryId, 6u) << "走る is a verb; the answer is an adjective";
        EXPECT_NE(c.entryId, 1u) << "the prompt itself is not a choice";
    }
}

TEST(AntonymRound, EveryRecordedAntonymIsExcludedNotOnlyTheShownOne)
{
    Fixture f;
    // The engine's exclusion says 安全 also has 危ない recorded — it must not
    // appear even though it is not the pair being asked.
    const auto exclusion = [](uint32_t id) -> std::vector<uint32_t>
    { return id == 1 ? std::vector<uint32_t>{5} : std::vector<uint32_t>{}; };
    Word risky2 = f.risky;
    risky2.glosses = {"perilous"}; // no longer a gloss-sharer, so only the exclusion can remove it
    f.candidates[4] = risky2;
    const auto r = generateRound(f.pool, f.candidates, 3, 0.0f, 1.0f, exclusion);
    ASSERT_TRUE(r.has_value());
    for (const auto &c : r->choices)
    {
        EXPECT_NE(c.entryId, 5u);
    }
}

TEST(AntonymRound, SenseIndexSelectsThatGloss)
{
    Fixture f;
    Word down = mk(2, "\xE3\x83\x80\xE3\x82\xA6\xE3\x83\xB3", "\xE3\x81\xA0\xE3\x81\x86\xE3\x82\x93",
                   {"down (direction)", "knocked down", "feathers"});
    f.pool = {Pair{f.safe, std::nullopt, down, 2}};
    f.candidates[1] = down;
    const auto r = generateRound(f.pool, f.candidates, 1, 0.0f, 1.0f, nullptr);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->gloss, "knocked down");
}

TEST(AntonymRound, NulloptRatherThanPaddingWhenNoFairCandidate)
{
    Fixture f;
    // Only wrong-kind and gloss-sharing candidates remain.
    f.candidates = {f.safe, f.danger, f.risky, f.run};
    EXPECT_FALSE(generateRound(f.pool, f.candidates, 9, 0.0f, 1.0f, nullptr).has_value());
}

TEST(AntonymRound, DeterministicUnderSeed)
{
    Fixture f;
    const auto a = generateRound(f.pool, f.candidates, 42, 0.0f, 1.0f, nullptr);
    const auto b = generateRound(f.pool, f.candidates, 42, 0.0f, 1.0f, nullptr);
    ASSERT_TRUE(a && b);
    ASSERT_EQ(a->choices.size(), b->choices.size());
    for (std::size_t i = 0; i < a->choices.size(); ++i)
    {
        EXPECT_EQ(a->choices[i].entryId, b->choices[i].entryId);
    }
    EXPECT_EQ(a->correctIndex, b->correctIndex);
}
