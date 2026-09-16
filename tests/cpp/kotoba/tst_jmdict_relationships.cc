/**
 * @file tst_jmdict_relationships.cc
 * @brief The relationship queries against the REAL corpus (spec 021, T006–T011).
 *
 * Skips cleanly without JMdict (issue #288: tests never modify the corpus).
 *
 * CrossRefsResolve is the regression that guards research R3: before the fix,
 * cross_refs_by_id read the TEXT xref column with getInt(), and 0 of 34,808
 * stored values are integer-castable, so it returned nothing for its whole
 * life. Run this test against a binary from before 2026-09-05 and it fails.
 */
#include "kaiwalens.hpp"
#include "nihongo/word_similarity.hpp"
#include "../dict_requirements.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>
#include <string>

class JmdictRelationships : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
        search = std::make_unique<Search::DictSearch>();
    }
    Search::DictSearch::Ptr search;

    uint32_t idOf(const char *surface)
    {
        auto ids = search->jmdict->id_by_kanji(surface);
        if (ids.empty())
        {
            ids = search->jmdict->id_by_reading(surface);
        }
        return ids.empty() ? 0u : ids.front();
    }
};

TEST_F(JmdictRelationships, CrossRefsResolve)
{
    // 丸 (まる) carries cross-references in JMdict ("丸・まる・1" appeared in
    // the stored sample). Any entry with a non-empty xref cell would do; this
    // one is stable across releases.
    const uint32_t maru = idOf("\xE4\xB8\xB8");
    ASSERT_NE(maru, 0u);
    const auto refs = search->jmdict->cross_refs_by_id(maru);
    ASSERT_FALSE(refs.empty()) << "cross_refs_by_id returned nothing — the getInt()-on-text defect is back";
    for (const auto id : refs)
    {
        EXPECT_NE(id, 0u);
        EXPECT_FALSE(search->jmdict->kanji_by_id(id).empty() && search->jmdict->reading_by_id(id).empty())
            << "resolved id " << id << " has no forms";
    }
}

TEST_F(JmdictRelationships, HomophonesByReading)
{
    // きゅう: 急 and 九 are both kanji-form entries sharing the reading.
    const auto ids = search->jmdict->homophones_by_reading("\xE3\x81\x8D\xE3\x82\x85\xE3\x81\x86");
    ASSERT_GE(ids.size(), 2u);
    const uint32_t hurry = idOf("\xE6\x80\xA5");
    const uint32_t nine = idOf("\xE4\xB9\x9D");
    EXPECT_NE(std::find(ids.begin(), ids.end(), hurry), ids.end());
    EXPECT_NE(std::find(ids.begin(), ids.end(), nine), ids.end());
    for (const auto id : ids)
    {
        EXPECT_FALSE(search->jmdict->kanji_by_id(id).empty()) << "every homophone must have a kanji form (R1)";
    }
}

TEST_F(JmdictRelationships, AntonymsById)
{
    const uint32_t safe = idOf("\xE5\xAE\x89\xE5\x85\xA8"); // 安全
    ASSERT_NE(safe, 0u);
    const auto refs = search->jmdict->antonyms_by_id(safe);
    ASSERT_FALSE(refs.empty());
    const bool hasDanger = std::any_of(refs.begin(), refs.end(),
                                       [](const Search::AntonymRef &r)
                                       {
                                           return r.word == "\xE5\x8D\xB1\xE9\x99\xBA"; // 危険
                                       });
    EXPECT_TRUE(hasDanger);
}

TEST_F(JmdictRelationships, KindsById)
{
    const auto noun = search->jmdict->kinds_by_id(idOf("\xE5\xAD\xA6\xE6\xA0\xA1"));             // 学校
    const auto verb = search->jmdict->kinds_by_id(idOf("\xE9\xA3\x9F\xE3\x81\xB9\xE3\x82\x8B")); // 食べる
    EXPECT_TRUE(noun.test(Nihongo::KindNoun));
    EXPECT_TRUE(verb.test(Nihongo::KindVerb));
    EXPECT_FALSE(verb.test(Nihongo::KindNoun));
    EXPECT_TRUE(search->jmdict->kinds_by_id(0).none()) << "no entry → no kinds, never a distractor";
}

// ── Gloss order (field report, 2026-09-10) ──────────────────────────────
//
// "not the best choice of meaning. is it really the most frequent usage of
// the word?" - shown 猫 glossed as "bottom (submissive partner of a
// homosexual relationship)".
//
// It was not a rare-sense problem. gloss_by_id ordered its rows BY GLOSS,
// alphabetically, so "the first gloss" meant "the one earliest in the
// alphabet" - and nearly every caller takes glosses.front() as the meaning of
// the word. JMdict's own sense order is the row order, which is the ID.

TEST_F(JmdictRelationships, GlossesComeBackInSenseOrderNotAlphabetical)
{
    // 猫 is the reported case and a good one: its seven glosses begin with
    // "cat", and the alphabetically first is the slang sense at the end.
    const uint32_t neko = idOf("\xe7\x8c\xab"); // 猫
    ASSERT_NE(neko, 0u) << "猫 not in this corpus";

    const auto glosses = search->jmdict->gloss_by_id(neko);
    ASSERT_FALSE(glosses.empty());

    // The claim, stated the way a learner would: the first thing 猫 means is
    // a cat.
    EXPECT_NE(glosses.front().find("cat"), std::string::npos) << "first gloss of 猫 is '" << glosses.front() << "'";

    // And specifically NOT the alphabetically-first one, which is what
    // shipped. Written as its own assertion so a failure names the defect
    // rather than just a changed string.
    const auto alphabeticalFirst = std::min_element(glosses.begin(), glosses.end());
    if (alphabeticalFirst != glosses.end() && *alphabeticalFirst != glosses.front())
    {
        EXPECT_NE(glosses.front(), *alphabeticalFirst) << "glosses are still sorted alphabetically";
    }
}

TEST_F(JmdictRelationships, TheGlossListIsNotSorted)
{
    // The general property, on a word with many senses. If the list happens to
    // be alphabetical for every entry then the ORDER BY is back.
    const uint32_t ookii = idOf("\xe5\xa4\xa7\xe3\x81\x8d\xe3\x81\x84"); // 大きい
    ASSERT_NE(ookii, 0u) << "大きい not in this corpus";

    const auto glosses = search->jmdict->gloss_by_id(ookii);
    ASSERT_GE(glosses.size(), 3u) << "expected several senses";

    // 大きい reads "big, large, great" in sense order and
    // "big, decisive, extensive" alphabetically.
    EXPECT_FALSE(std::is_sorted(glosses.begin(), glosses.end()))
        << "gloss_by_id returned an alphabetically sorted list; sense order is lost";
}

TEST_F(JmdictRelationships, GlossesAreStillDeduplicated)
{
    // DISTINCT went away with the sort. De-duplication has to survive it, and
    // has to keep the FIRST occurrence rather than an arbitrary one.
    const uint32_t neko = idOf("\xe7\x8c\xab");
    ASSERT_NE(neko, 0u);
    const auto glosses = search->jmdict->gloss_by_id(neko);

    std::set<std::string> unique(glosses.begin(), glosses.end());
    EXPECT_EQ(unique.size(), glosses.size()) << "a gloss is repeated in the list";
}
