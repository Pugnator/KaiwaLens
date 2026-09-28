/**
 * @file tst_version_compare.cc
 * @brief Which version is newer (update/update_checker.hpp). The manifest's
 * version comes from a server: whatever it says must be compared, never
 * thrown on.
 */
#include <gtest/gtest.h>

#include "update/update_checker.hpp"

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

TEST(VersionCompare, APartThatIsNotANumberCountsAsZero)
{
    EXPECT_NO_THROW((void)Update::isNewerVersion("0.70.39", "0.70.x"));
    EXPECT_FALSE(Update::isNewerVersion("0.70.39", "0.70.x"));
    EXPECT_FALSE(Update::isNewerVersion("0.70.39", ""));
}
