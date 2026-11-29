/**
 * @file tst_version_compare.cc
 * @brief Which version is newer (update/update_checker.hh). The manifest's
 * version comes from a server: whatever it says must be compared, never
 * thrown on.
 */
#include <gtest/gtest.h>

#include "update/update_checker.hh"
#include "update/version.hh"

#include <array>
#include <string_view>

TEST(VersionCompare, AHigherPartIsNewer)
{
    EXPECT_TRUE(Update::isNewerVersion("0.70.39", "0.70.40"));
    EXPECT_TRUE(Update::isNewerVersion("0.60.40", "0.70.1"));
    EXPECT_TRUE(Update::isNewerVersion("0.9", "0.10")) << "compared as numbers, not text";
    EXPECT_FALSE(Update::isNewerVersion("0.70.40", "0.70.39"));
    EXPECT_FALSE(Update::isNewerVersion("0.70.39", "0.70.39"));
}

TEST(VersionCompare, APartTooLargeForANumberIsNotThrownOn)
{
    // std::stoi threw out_of_range on this, on the update check's thread,
    // where nothing caught it.
    EXPECT_NO_THROW((void)Update::isNewerVersion("0.70.39", "0.70.99999999999"));
    EXPECT_NO_THROW((void)Update::isNewerVersion("0.70.99999999999", "0.70.39"));
}

TEST(VersionCompare, SomethingThatIsNotAVersionIsNeverAnUpdate)
{
    EXPECT_NO_THROW((void)Update::isNewerVersion("0.70.39", "0.70.x"));
    EXPECT_FALSE(Update::isNewerVersion("0.70.39", "0.70.x"));
    EXPECT_FALSE(Update::isNewerVersion("0.70.39", ""));
}

// The public order, docs/VERSIONING-AND-LAUNCH-PLAN.md section 1: each
// version ranks above every one before it.
TEST(VersionOrder, ThePublicVersionsRankInTheOrderAPersonSeesThem)
{
    constexpr std::array<std::string_view, 10> kInOrder = {
        "0.91.6",     "0.99.0",     "0.99.1", "1.0.0-beta.1", "1.0.0-beta.2",
        "1.0.0-rc.1", "1.0.0-rc.2", "1.0.0",  "1.0.1",        "1.1.0",
    };
    for (std::size_t i = 0; i < kInOrder.size(); ++i)
    {
        for (std::size_t j = 0; j < kInOrder.size(); ++j)
        {
            const std::int32_t want = i < j ? -1 : (i > j ? 1 : 0);
            EXPECT_EQ(Update::compareVersions(kInOrder[i], kInOrder[j]), want) << kInOrder[i] << " vs " << kInOrder[j];
        }
    }
}

TEST(VersionOrder, AReleaseCandidateIsOfferedTheReleaseAndNeverTheReverse)
{
    // The trap the old comparison fell into: 1.0.0-rc.1 read as 1.0.0.1,
    // above 1.0.0, so a tester on a candidate was never offered the release.
    EXPECT_TRUE(Update::isNewerVersion("1.0.0-rc.2", "1.0.0"));
    EXPECT_FALSE(Update::isNewerVersion("1.0.0", "1.0.0-rc.2"));
    EXPECT_TRUE(Update::isNewerVersion("1.0.0-rc.2", "1.0.0-rc.10")) << "K compared as a number";
    EXPECT_TRUE(Update::isNewerVersion("0.91.6", "0.99.0"));
    EXPECT_TRUE(Update::isNewerVersion("0.99.7", "1.0.0-rc.1"));
}

TEST(VersionOrder, ADevBuildIsNeverOfferedAnUpdateNorOfferedAsOne)
{
    EXPECT_FALSE(Update::isNewerVersion("0.93.10-dev", "0.93.11"));
    EXPECT_FALSE(Update::isNewerVersion("0.93.10", "0.93.11-dev"));
    // It ranks just below the version it is built towards.
    EXPECT_LT(Update::compareVersions("0.93.10-dev", "0.93.10"), 0);
    EXPECT_GT(Update::compareVersions("0.93.10-dev", "0.93.9"), 0);
    EXPECT_LT(Update::compareVersions("1.0.0-rc.1-dev", "1.0.0-rc.1"), 0);
    EXPECT_TRUE(Update::isDevVersion("1.0.0-rc.1-dev"));
    EXPECT_FALSE(Update::isDevVersion("1.0.0-rc.1"));
    EXPECT_EQ(Update::withoutDev("0.93.10-dev"), "0.93.10");
    EXPECT_EQ(Update::withoutDev("0.93.10"), "0.93.10");
}

TEST(VersionOrder, OnlyTheSchemesFormsAreVersions)
{
    for (const std::string_view bad : {"", "1", "1.", "1.2.", "1.2.3.4", "v1.2.3", "1.2.3-rc", "1.2.3-rc.",
                                       "1.2.3-alpha.1", "1.2.3-rc.1x", "1.2.3 ", "0.70.99999999999", "1.2.3-dev-dev"})
    {
        EXPECT_FALSE(Update::parseVersion(bad).has_value()) << "'" << bad << "'";
    }
    const auto v = Update::parseVersion("1.0.0-rc.3-dev");
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(v->numbers, (std::array<std::uint32_t, 3>{1, 0, 0}));
    EXPECT_EQ(v->stage, Update::Version::Stage::ReleaseCandidate);
    EXPECT_EQ(v->stageNumber, 3u);
    EXPECT_TRUE(v->dev);
    EXPECT_EQ(Update::compareVersions("0.9", "0.9.0"), 0) << "the versions before 0.40 had two numbers";
}
