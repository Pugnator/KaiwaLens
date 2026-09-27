/**
 * @file tst_kotoba_antonym.cc
 * @brief The reference-cell parser (T004) and the Antonym round (T028).
 *
 * Synthetic data only. Without kotoba_antonym.cc nothing here links; without
 * the fairness rules inside generateRound the assertions below fail.
 */
#include "nihongo/kotoba_antonym.hpp"

#include <gtest/gtest.h>

#include <deque>
#include <set>
#include <string>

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
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    ASSERT_EQ(a->choices.size(), b->choices.size());
    for (std::size_t i = 0; i < a->choices.size(); ++i)
    {
        EXPECT_EQ(a->choices[i].entryId, b->choices[i].entryId);
    }
    EXPECT_EQ(a->correctIndex, b->correctIndex);
}

// ── Repetition (player report: "opposites - I like it but too many
//    repetitions") ─────────────────────────────────────────────────────────

namespace
{
/// A pool of `n` independent pairs, so a draw has somewhere to go.
struct BigFixture
{
    std::vector<Word> words;
    std::vector<Pair> pool;
    std::vector<Word> candidates;

    explicit BigFixture(uint32_t n)
    {
        for (uint32_t i = 0; i < n; ++i)
        {
            // Distinct glosses: sharing one would make candidates unfair and
            // is a different rule's business.
            const std::string a = "word" + std::to_string(i * 2);
            const std::string b = "word" + std::to_string(i * 2 + 1);
            words.push_back(mk(i * 2 + 1, a.c_str(), a.c_str(), {a}));
            words.push_back(mk(i * 2 + 2, b.c_str(), b.c_str(), {b}));
        }
        for (uint32_t i = 0; i < n; ++i)
        {
            pool.push_back(Pair{words[std::size_t{i} * 2], std::nullopt, words[std::size_t{i} * 2 + 1], std::nullopt});
        }
        candidates = words;
    }
};
} // namespace

TEST(AntonymRepetition, RecentPromptsAreAvoided)
{
    // The direct statement of the fix: a prompt named as recent does not come
    // back while alternatives exist.
    BigFixture f(12);
    std::vector<uint32_t> recent;
    for (const auto &p : f.pool)
    {
        if (recent.size() < 11)
        {
            recent.push_back(p.word.entryId);
        }
    }

    // Eleven of twelve prompts are excluded; every seed must find the twelfth.
    for (uint32_t seed = 0; seed < 40; ++seed)
    {
        const auto r = generateRound(f.pool, f.candidates, seed, 0.0f, 1.0f, nullptr, recent);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        EXPECT_EQ(r->promptEntryId, f.pool.back().word.entryId)
            << "seed " << seed << " reused a prompt that was listed as recent";
    }
}

TEST(AntonymRepetition, AvoidanceYieldsRatherThanRefuseARound)
{
    // Every prompt is recent. A round must still be produced: for a small pool
    // a repeat is better than a mode that will not start, which is why recent
    // prompts are ordered last rather than removed.
    BigFixture f(4);
    std::vector<uint32_t> recent;
    for (const auto &p : f.pool)
    {
        recent.push_back(p.word.entryId);
    }
    const auto r = generateRound(f.pool, f.candidates, 5, 0.0f, 1.0f, nullptr, recent);
    EXPECT_TRUE(r.has_value()) << "exhausted avoidance must fall back, not fail";
}

TEST(AntonymRepetition, ConsecutiveRoundsStopRepeatingThemselves)
{
    // The measurement that matches the report. Play 30 rounds the way the
    // engine does - feeding back what was just asked - and count repeats.
    //
    // Without the feedback this is an independent uniform draw over 30 pairs,
    // where the birthday problem predicts a repeat within the first handful of
    // rounds and many across thirty. With it, the recent window cannot be
    // re-drawn at all.
    BigFixture f(30);
    const std::size_t depth = f.pool.size() / 3; // the engine's rule

    std::deque<uint32_t> recentRing;
    std::vector<uint32_t> asked;
    for (uint32_t seed = 1; seed <= 30; ++seed)
    {
        const std::vector<uint32_t> recent(recentRing.begin(), recentRing.end());
        const auto r = generateRound(f.pool, f.candidates, seed, 0.0f, 1.0f, nullptr, recent);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        asked.push_back(r->promptEntryId);
        recentRing.push_back(r->promptEntryId);
        while (recentRing.size() > depth)
        {
            recentRing.pop_front();
        }
    }

    // No prompt may recur inside the avoidance window.
    for (std::size_t i = 0; i < asked.size(); ++i)
    {
        for (std::size_t j = i + 1; j < asked.size() && j <= i + depth; ++j)
        {
            EXPECT_NE(asked[i], asked[j]) << "prompt repeated after only " << (j - i) << " rounds";
        }
    }

    // And the variety is real, not one word alternating with another.
    const std::set<uint32_t> distinct(asked.begin(), asked.end());
    EXPECT_GE(distinct.size(), 15u) << "30 rounds over 30 pairs produced only " << distinct.size() << " distinct words";
}

TEST(AntonymRepetition, ASeedStillDecidesTheRoundCompletely)
{
    // Determinism is what the mode's other tests rest on, and shuffling the
    // draw order must not cost it.
    BigFixture f(10);
    const std::vector<uint32_t> recent{f.pool[0].word.entryId, f.pool[1].word.entryId};
    const auto a = generateRound(f.pool, f.candidates, 1234, 0.0f, 1.0f, nullptr, recent);
    const auto b = generateRound(f.pool, f.candidates, 1234, 0.0f, 1.0f, nullptr, recent);
    ASSERT_TRUE(a.has_value());
    ASSERT_TRUE(b.has_value());
    EXPECT_EQ(a->promptEntryId, b->promptEntryId);
    EXPECT_EQ(a->correctIndex, b->correctIndex);
}

TEST(AntonymRepetition, TheDrawReachesTheWholePoolNotJustEightOfIt)
{
    // The draw used to take 8 samples WITH REPLACEMENT and give up, which both
    // wasted attempts on pairs it had already seen and biased selection toward
    // whatever satisfied the band early. Walking a permutation should spread
    // across the pool.
    BigFixture f(40);
    std::set<uint32_t> seen;
    for (uint32_t seed = 0; seed < 120; ++seed)
    {
        const auto r = generateRound(f.pool, f.candidates, seed, 0.0f, 1.0f, nullptr, {});
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        seen.insert(r->promptEntryId);
    }
    EXPECT_GE(seen.size(), 25u) << "120 rounds only ever reached " << seen.size() << " of 40 pairs";
}
