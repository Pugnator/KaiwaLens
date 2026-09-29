/**
 * @file tst_self_path.cc
 * @brief The core finds its own executable on every system (spec 028 T007).
 *
 * Linux reads /proc/self/exe, which macOS does not have. Without a path the
 * settings found no folder beside the executable and Lua no library to
 * require, so this runs on every system the suite runs on.
 */

#include <gtest/gtest.h>

#include "util/self_path.hh"

#include <filesystem>

TEST(SelfPath, IsAbsoluteAndNamesThisTestBinary)
{
    const auto self = Util::selfPath();
    ASSERT_FALSE(self.empty());
    EXPECT_TRUE(self.is_absolute()) << self;
    EXPECT_TRUE(std::filesystem::is_regular_file(self)) << self;
    // cpp_tests, cpp_tests.exe: whatever the system appends to the name.
    EXPECT_EQ(self.stem(), "cpp_tests") << self;
}
