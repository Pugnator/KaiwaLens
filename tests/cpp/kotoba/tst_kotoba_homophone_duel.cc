/**
 * @file tst_kotoba_homophone_duel.cc
 * @brief Homophone Duel rules on synthetic groups (spec 021, T013).
 *
 * Without kotoba_homophone_duel.cc nothing links; without the fairness and
 * banding rules inside generateRound the assertions below fail.
 */
#include "nihongo/kotoba_homophone_duel.hpp"

#include <gtest/gtest.h>

#include <algorithm>

using namespace Kotoba::HomophoneDuel;

namespace
{
Member mk(uint32_t id, const char *surface, std::vector<std::string> glosses, int level = 5, uint32_t common = 10)
{
    Member m;
    m.entryId = id;
    m.surface = surface;
    m.reading = "\xE3\x81\x8D\xE3\x82\x85\xE3\x81\x86"; // きゅう
    m.glosses = std::move(glosses);
    m.level = level;
    m.commonness = common;
    return m;
}

/// きゅう: 急 (hurry, N4) · 球 (ball, N3) · 給 (salary, N2) · 旧 (old, N2) · 九 (nine, N5)
std::vector<Group> kyuu()
{
    Group g;
    g.reading = "\xE3\x81\x8D\xE3\x82\x85\xE3\x81\x86";
    g.members = {
        mk(1, "\xE6\x80\xA5", {"hurry", "urgent"}, 4, 50),
        mk(2, "\xE7\x90\xA3", {"ball", "sphere"}, 3, 30),
        mk(3, "\xE7\xB5\xA6", {"salary"}, 2, 20),
        mk(4, "\xE6\x97\xA7", {"old", "former"}, 2, 25),
        mk(5, "\xE4\xB9\x9D", {"nine"}, 5, 90),
    };
    return {g};
}
} // namespace

TEST(HomophoneDuel, NoRivalCarriesThePromptedGloss)
{
    // Held by value on purpose. This used to say
    //     const auto &members = kyuu().front().members;
    // inside the loop, which binds a reference into a temporary vector that
    // dies at the end of that statement - lifetime extension does not reach
    // a member of a member. It read fine and passed on a developer machine
    // for as long as the freed memory happened to still hold the group, and
    // failed the first time CI ran the suite (#379).
    const auto groups = kyuu();
    const auto &members = groups.front().members;

    for (uint32_t seed = 1; seed < 40; ++seed)
    {
        const auto r = generateRound(kyuu(), seed, Band::Hard, 3);
        ASSERT_TRUE(r.has_value()) << "seed " << seed;
        const auto &target = r->choices[static_cast<std::size_t>(r->correctIndex)];
        for (std::size_t i = 0; i < r->choices.size(); ++i)
        {
            if (static_cast<int>(i) == r->correctIndex)
            {
                continue;
            }
            // Find the member behind this choice, to ask satisfiesPrompt.
            const auto it = std::find_if(members.begin(), members.end(),
                                         [&](const Member &m) { return m.entryId == r->choices[i].entryId; });
            ASSERT_NE(it, members.end());
            EXPECT_FALSE(satisfiesPrompt(*it, r->gloss)) << target.surface << " vs " << it->surface;
        }
    }
}

TEST(HomophoneDuel, NulloptNotPaddingWhenEveryGlossIsShared)
{
    Group g;
    g.reading = "\xE3\x81\xAA\xE3\x81\x8F";
    g.members = {mk(1, "\xE6\xB3\xA3\xE3\x81\x8F", {"cry"}), mk(2, "\xE5\x97\x9A\xE3\x81\x8F", {"cry"})};
    EXPECT_FALSE(generateRound({g}, 5, Band::Hard, 5).has_value());
}

TEST(HomophoneDuel, DeterministicUnderSeedAndDifferentAcrossSeeds)
{
    const auto a = generateRound(kyuu(), 11, Band::Hard, 3);
    const auto b = generateRound(kyuu(), 11, Band::Hard, 3); //-V656
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    ASSERT_EQ(a->choices.size(), b->choices.size());
    for (std::size_t i = 0; i < a->choices.size(); ++i)
    {
        EXPECT_EQ(a->choices[i].entryId, b->choices[i].entryId);
    }
    bool differs = false;
    for (uint32_t s = 12; s < 40 && !differs; ++s)
    {
        const auto c = generateRound(kyuu(), s, Band::Hard, 3);
        ASSERT_TRUE(c);
        differs = c->targetEntryId != a->targetEntryId || c->choices.front().entryId != a->choices.front().entryId;
    }
    EXPECT_TRUE(differs);
}

TEST(HomophoneDuel, RivalsAreAtMostThreeAndAtLeastOne)
{
    for (uint32_t seed = 1; seed < 20; ++seed)
    {
        const auto r = generateRound(kyuu(), seed, Band::Hard, 3);
        ASSERT_TRUE(r);
        EXPECT_GE(r->choices.size(), 2u);
        EXPECT_LE(r->choices.size(), 4u);
    }
}

TEST(HomophoneDuel, EasyBandExcludesRivalsAboveTheLearner)
{
    // Learner at N5: Easy admits only level-5 words; the group has one, so a
    // window of two members cannot form and the round is refused rather than
    // padded with an N2 word the learner has never met.
    EXPECT_FALSE(generateRound(kyuu(), 3, Band::Easy, 5).has_value());
    // At N3, Easy admits N3/N4/N5: 急, 球, 九.
    const auto r = generateRound(kyuu(), 3, Band::Easy, 3);
    ASSERT_TRUE(r);
    for (const auto &c : r->choices)
    {
        EXPECT_NE(c.entryId, 3u) << "給 is N2, above an N3 learner";
        EXPECT_NE(c.entryId, 4u) << "旧 is N2, above an N3 learner";
    }
}

TEST(HomophoneDuel, ChoicesCarryTheirOwnGlossForTheResultScreen)
{
    const auto r = generateRound(kyuu(), 2, Band::Hard, 3);
    ASSERT_TRUE(r);
    for (const auto &c : r->choices)
    {
        EXPECT_FALSE(c.gloss.empty());
        EXPECT_FALSE(c.surface.empty());
    }
}
