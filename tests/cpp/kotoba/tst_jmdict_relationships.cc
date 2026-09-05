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
