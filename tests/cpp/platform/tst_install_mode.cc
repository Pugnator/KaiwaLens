/**
 * @file tst_install_mode.cc
 * @brief The install mode from where the executable is (spec 027 T013,
 * research R7, contracts/platform-install.md).
 *
 * The mode decides how an update is installed: an all-users copy needs an
 * administrator's approval, a per-user one never does. The paths are
 * injected, so the rule is checked here on either system.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/install.hpp"

#include <filesystem>
#include <vector>

using namespace Kaiwa::Platform::Install;

namespace
{
const std::vector<std::filesystem::path> kProgramFiles{"C:/Program Files", "C:/Program Files (x86)"};
} // namespace

TEST(InstallMode, UnderProgramFilesIsForEveryone)
{
    EXPECT_EQ(modeFromPaths("C:/Program Files/KaiwaLens", kProgramFiles, false), Mode::AllUsers);
    EXPECT_EQ(modeFromPaths("C:/Program Files (x86)/KaiwaLens", kProgramFiles, false), Mode::AllUsers);
}

TEST(InstallMode, UnderTheAccountsProgramsIsForThisAccount)
{
    EXPECT_EQ(modeFromPaths("C:/Users/aki/AppData/Local/Programs/KaiwaLens", kProgramFiles, false), Mode::CurrentUser);
    // The layout before spec 027, and a portable copy anywhere.
    EXPECT_EQ(modeFromPaths("C:/Users/aki/AppData/Roaming/KaiwaLens", kProgramFiles, false), Mode::CurrentUser);
    EXPECT_EQ(modeFromPaths("D:/Tools/KaiwaLens", kProgramFiles, false), Mode::CurrentUser);
}

TEST(InstallMode, ABuildTreeIsABuildTreeEvenUnderProgramFiles)
{
    EXPECT_EQ(modeFromPaths("C:/Program Files/KaiwaLens", kProgramFiles, true), Mode::DevBuild);
    EXPECT_EQ(modeFromPaths("E:/work/KaiwaLens/build/bin", kProgramFiles, true), Mode::DevBuild);
}

TEST(InstallMode, OnlyWholeFolderNamesMatch)
{
    // "C:/Program Files" is a prefix of both, and holds neither.
    const std::vector<std::filesystem::path> only64{"C:/Program Files"};
    EXPECT_EQ(modeFromPaths("C:/Program Files (x86)/KaiwaLens", only64, false), Mode::CurrentUser);
    EXPECT_EQ(modeFromPaths("C:/Program FilesExtra/KaiwaLens", only64, false), Mode::CurrentUser);
    EXPECT_EQ(modeFromPaths("C:/Program Files", only64, false), Mode::CurrentUser) << "the folder itself";
}

TEST(InstallMode, CaseAndSlashesDoNotMatter)
{
    EXPECT_EQ(modeFromPaths("c:\\program files\\KaiwaLens", kProgramFiles, false), Mode::AllUsers);
    EXPECT_EQ(modeFromPaths("C:/PROGRAM FILES/KaiwaLens", {"C:\\Program Files\\"}, false), Mode::AllUsers);
}

TEST(InstallMode, AMissingKnownFolderMatchesNothing)
{
    // SHGetKnownFolderPath failed: an empty entry must not match every path.
    EXPECT_EQ(modeFromPaths("C:/Users/aki/AppData/Local/Programs/KaiwaLens", {"", ""}, false), Mode::CurrentUser);
}

TEST(InstallMode, EachModeHasAName)
{
    EXPECT_STREQ(name(Mode::CurrentUser), "current user");
    EXPECT_STREQ(name(Mode::AllUsers), "all users");
    EXPECT_STREQ(name(Mode::DevBuild), "build tree");
    EXPECT_STREQ(name(Mode::Package), "package");
}
