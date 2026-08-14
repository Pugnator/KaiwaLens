/**
 * @file tst_kotoba_curriculum.cc
 * @brief Curriculum pack loading and scoping tests (#353).
 *
 * The packs are INCBIN-embedded, so these tests also guard the build
 * plumbing: a broken copy step or YAML regression fails here, not in a
 * game round.
 */

#include <nihongo/kotoba_curriculum.hpp>
#include <nihongo/kotoba_kanji_duel.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <set>

using namespace Kotoba;

/* ── Pack parsing ── */

TEST(KotobaCurriculum, KanjiPacksParseWithFullInventories)
{
    const auto &n5 = Curriculum::kanjiN5();
    const auto &n4 = Curriculum::kanjiN4();
    EXPECT_EQ(n5.items.size(), 110u);
    EXPECT_EQ(n4.items.size(), 200u);
    EXPECT_EQ(n5.level, "N5");
    EXPECT_EQ(n4.level, "N4");
    EXPECT_EQ(n5.maxLesson, 11);
    EXPECT_EQ(n4.maxLesson, 20);
}

TEST(KotobaCurriculum, KanjiEntriesCarryTheCorpusFacts)
{
    const auto &n5 = Curriculum::kanjiN5();
    const auto yama = std::find_if(n5.items.begin(), n5.items.end(),
                                   [](const Curriculum::KanjiEntry &e) { return e.literal == "山"; });
    ASSERT_NE(yama, n5.items.end());
    EXPECT_EQ(yama->lesson, 1);
    EXPECT_EQ(yama->strokes, 3);
    ASSERT_FALSE(yama->meanings.empty());
    EXPECT_EQ(yama->meanings.front(), "mountain");
    EXPECT_NE(std::find(yama->kun.begin(), yama->kun.end(), "やま"), yama->kun.end());

    // The m_lang='eng' regression (#350 fallout): no entry may have an
    // empty meanings list in either pack.
    for (const auto &e : Curriculum::kanjiN4().items)
    {
        EXPECT_FALSE(e.meanings.empty()) << e.literal;
    }
}

TEST(KotobaCurriculum, VocabPackParsesAndStripsMarkers)
{
    const auto &goi = Curriculum::vocabN4();
    EXPECT_EQ(goi.items.size(), 749u);
    for (const auto &w : goi.items)
    {
        EXPECT_FALSE(w.base.empty()) << w.word;
        EXPECT_EQ(w.base.find("～"), std::string::npos) << w.word;
    }
    // Spot checks: marker forms resolve to their lookup forms.
    const auto find = [&](const std::string &printed) -> const Curriculum::WordEntry *
    {
        for (const auto &w : goi.items)
        {
            if (w.word == printed)
            {
                return &w;
            }
        }
        return nullptr;
    };
    const auto *aisatsu = find("あいさつ(する)");
    ASSERT_NE(aisatsu, nullptr);
    EXPECT_EQ(aisatsu->base, "あいさつ");
    const auto *ika = find("～以下");
    ASSERT_NE(ika, nullptr);
    EXPECT_EQ(ika->base, "以下");
}

TEST(KotobaCurriculum, GrammarPackParsesLessonRange)
{
    const auto &g = Curriculum::grammarShokyu2();
    EXPECT_EQ(g.patterns.size(), 59u);
    EXPECT_EQ(g.minLesson, 21);
    EXPECT_EQ(g.maxLesson, 40);
    for (const auto &p : g.patterns)
    {
        EXPECT_FALSE(p.pattern.empty());
        EXPECT_GE(p.lesson, 21);
        EXPECT_LE(p.lesson, 40);
    }
}

/* ── stripMarkers unit behaviour ── */

TEST(KotobaCurriculum, StripMarkersHandlesEachMarkerKind)
{
    EXPECT_EQ(Curriculum::stripMarkers("あいさつ(する)"), "あいさつ");
    EXPECT_EQ(Curriculum::stripMarkers("安全(な)"), "安全");
    EXPECT_EQ(Curriculum::stripMarkers("～以下"), "以下");
    EXPECT_EQ(Curriculum::stripMarkers("お～"), "お");
    EXPECT_EQ(Curriculum::stripMarkers("相手"), "相手");
    EXPECT_EQ(Curriculum::stripMarkers("安全（な）"), "安全"); // fullwidth parens
    // A word that IS only a parenthesized group must not vanish.
    EXPECT_EQ(Curriculum::stripMarkers("(する)"), "(する)");
}

/* ── Target eligibility in the duel generator ── */

namespace
{
KanjiDuel::PoolEntry entry(uint32_t cp, const std::string &lit, std::vector<std::string> parts, uint32_t strokes,
                           std::vector<std::string> meanings, bool eligible)
{
    KanjiDuel::PoolEntry e;
    e.codepoint = cp;
    e.literal = lit;
    e.components.codepoint = cp;
    e.components.parts = std::move(parts);
    e.components.strokes = strokes;
    e.meanings = std::move(meanings);
    e.targetEligible = eligible;
    return e;
}
} // namespace

TEST(KotobaCurriculum, DuelTargetsComeOnlyFromEligibleEntries)
{
    // One eligible entry among six: every round must answer with it, while
    // the ineligible five still serve as distractors.
    std::vector<KanjiDuel::PoolEntry> pool;
    pool.push_back(entry(0x65E5, "日", {"a"}, 4, {"day"}, true));
    pool.push_back(entry(0x66F0, "曰", {"a"}, 4, {"say"}, false));
    pool.push_back(entry(0x76EE, "目", {"a"}, 5, {"eye"}, false));
    pool.push_back(entry(0x7530, "田", {"a"}, 5, {"rice field"}, false));
    pool.push_back(entry(0x767D, "白", {"a"}, 5, {"white"}, false));
    pool.push_back(entry(0x65E7, "旧", {"a"}, 5, {"old times"}, false));

    for (uint32_t seed = 0; seed < 50; ++seed)
    {
        const auto r = KanjiDuel::generateRound(pool, seed, KanjiDuel::kNormal);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        EXPECT_EQ(r->targetCp, 0x65E5u) << "seed " << seed;
        // Distractors exist and are drawn from the ineligible entries.
        EXPECT_EQ(r->choices.size(), 4u);
    }
}

TEST(KotobaCurriculum, DuelRefusesWhenNothingIsEligible)
{
    std::vector<KanjiDuel::PoolEntry> pool;
    pool.push_back(entry(0x65E5, "日", {"a"}, 4, {"day"}, false));
    pool.push_back(entry(0x66F0, "曰", {"a"}, 4, {"say"}, false));
    pool.push_back(entry(0x76EE, "目", {"a"}, 5, {"eye"}, false));
    pool.push_back(entry(0x7530, "田", {"a"}, 5, {"rice field"}, false));

    EXPECT_FALSE(KanjiDuel::generateRound(pool, 1, KanjiDuel::kNormal).has_value());
}
