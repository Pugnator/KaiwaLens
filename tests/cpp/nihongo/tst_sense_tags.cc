/**
 * @file tst_sense_tags.cc
 * @brief The tag→group table that decides which senses a learner is shown.
 *
 * The table is the whole feature: get a tag into the wrong group and either a
 * learner reads something they asked not to, or ordinary vocabulary silently
 * disappears. Both fail quietly - a missing sense looks exactly like a word
 * that simply has fewer meanings - so the mapping is pinned here rather than
 * trusted.
 *
 * Pure: no corpus, no database, no settings file.
 */
#include <cstdint>
#include <gtest/gtest.h>

#include "nihongo/sense_tags.hh"

#include <set>
#include <string>

namespace
{
using Nihongo::SenseTags::Group;
using Nihongo::SenseTags::groupFromName;
using Nihongo::SenseTags::groupOfMiscTag;
using Nihongo::SenseTags::Mask;
using Nihongo::SenseTags::nameOf;

TEST(SenseTags, EveryGroupHasAUniqueSettingsName)
{
    // The names are the public interface - they appear in basic_settings.yml -
    // so a duplicate or an empty one would make a group unreachable.
    std::set<std::string> names;
    for (int32_t i = 0; i < static_cast<int32_t>(Group::Count); ++i)
    {
        const auto name = nameOf(static_cast<Group>(i));
        EXPECT_FALSE(name.empty()) << "group " << i << " has no name";
        EXPECT_TRUE(names.insert(std::string(name)).second) << "duplicate name " << name;
    }
    EXPECT_EQ(names.size(), static_cast<std::size_t>(Group::Count));
}

TEST(SenseTags, NamesRoundTrip)
{
    for (int32_t i = 0; i < static_cast<int32_t>(Group::Count); ++i)
    {
        const auto group = static_cast<Group>(i);
        EXPECT_EQ(groupFromName(nameOf(group)), group);
    }
}

TEST(SenseTags, AnUnknownNameIsRejectedRatherThanGuessed)
{
    // A typo in the hide list must not silently match something near it: the
    // result would be showing exactly the senses it was written to suppress.
    EXPECT_EQ(groupFromName("offensiv"), Group::Count);
    EXPECT_EQ(groupFromName("OFFENSIVE"), Group::Count) << "matching is exact, not case-folded";
    EXPECT_EQ(groupFromName(""), Group::Count);
}

TEST(SenseTags, TheReportedTagsLandWhereExpected)
{
    // The three that put this on screen: 猫's slang sense, 息子's vulgar one,
    // and the derogatory register beside them.
    EXPECT_EQ(groupOfMiscTag("slang"), Group::Slang);
    EXPECT_EQ(groupOfMiscTag("vulgar expression or word"), Group::Offensive);
    EXPECT_EQ(groupOfMiscTag("derogatory"), Group::Offensive);
    EXPECT_EQ(groupOfMiscTag("sensitive"), Group::Offensive);
    EXPECT_EQ(groupOfMiscTag("Internet slang"), Group::Slang);
    EXPECT_EQ(groupOfMiscTag("manga slang"), Group::Slang);
}

TEST(SenseTags, WritingAndFormationTagsAreNotARegister)
{
    // These describe how a word is WRITTEN or BUILT, not who should read it.
    // Grouping them would delete ordinary vocabulary - 11,771 senses are
    // "usually written using kana alone" on their own.
    for (const char *tag : {"word usually written using kana alone", "abbreviation", "onomatopoeic or mimetic word",
                            "yojijukugo", "idiomatic expression", "proverb"})
    {
        EXPECT_EQ(groupOfMiscTag(tag), Group::Count) << tag << " should belong to no group";
    }
}

TEST(SenseTags, AnUnrecognisedTagBelongsToNoGroup)
{
    // JMdict adds tags. An unknown one must be shown, not hidden: erring
    // toward hiding would quietly remove words as the dictionary grows.
    EXPECT_EQ(groupOfMiscTag("a tag JMdict has not invented yet"), Group::Count);
    EXPECT_EQ(groupOfMiscTag(""), Group::Count);
}

TEST(SenseTags, TheDefaultsHideRegisterAndKeepStyle)
{
    Mask mask;
    for (const auto group : Nihongo::SenseTags::defaultHidden())
    {
        mask.add(group);
    }

    // What a learner should not meet by accident.
    EXPECT_TRUE(mask.has(Group::Offensive));
    EXPECT_TRUE(mask.has(Group::Slang));
    EXPECT_TRUE(mask.has(Group::Obsolete));
    EXPECT_TRUE(mask.has(Group::Rare));
    EXPECT_TRUE(mask.has(Group::Dialect));
    EXPECT_TRUE(mask.has(Group::Names));

    // Keigo and set phrases are ordinary Japanese a learner needs, and are
    // shown unless explicitly listed.
    EXPECT_FALSE(mask.has(Group::Honorific));
    EXPECT_FALSE(mask.has(Group::Formal));
    EXPECT_FALSE(mask.has(Group::Jocular));
    EXPECT_FALSE(mask.has(Group::Gendered));
    EXPECT_FALSE(mask.has(Group::Childish));
}

TEST(SenseTags, AMaskHidesByTagText)
{
    Mask mask;
    mask.add(Group::Offensive);

    EXPECT_TRUE(mask.hidesMiscTag("vulgar expression or word"));
    EXPECT_FALSE(mask.hidesMiscTag("slang")) << "only the groups listed are hidden";
    EXPECT_FALSE(mask.hidesMiscTag("abbreviation"));
}

TEST(SenseTags, AnEmptyMaskHidesNothing)
{
    // The state a corpus without sense numbers falls back to, and the state
    // someone gets by emptying the list. It must be inert, not accidentally
    // hide group 0.
    const Mask mask;
    EXPECT_TRUE(mask.empty());
    EXPECT_FALSE(mask.has(Group::Offensive)) << "group 0 must not be hidden by an empty mask";
    EXPECT_FALSE(mask.hidesMiscTag("vulgar expression or word"));
}

TEST(SenseTags, CountIsNeverAddedToAMask)
{
    // groupOfMiscTag returns Count for "no group", and that value flows
    // straight into Mask::add from configuredMask. Adding it would set a bit
    // outside the enum.
    Mask mask;
    mask.add(Group::Count);
    EXPECT_TRUE(mask.empty());
}
} // namespace
