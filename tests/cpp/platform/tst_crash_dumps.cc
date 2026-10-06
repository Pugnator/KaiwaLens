/**
 * @file tst_crash_dumps.cc
 * @brief Which crash dumps a folder keeps (spec 027 T016, research R4):
 * the newest three, as Windows Error Reporting's DumpCount=3 did.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/crashdump.hh"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace Kaiwa::Platform::CrashDump;
namespace fs = std::filesystem;

namespace
{
fs::file_time_type at(int32_t minutes)
{
    return fs::file_time_type{} + std::chrono::minutes(minutes);
}
} // namespace

TEST(CrashDumps, TheOldestBeyondTheNewestThreeGo)
{
    const std::vector<DumpFile> dumps{
        {"a-0.70-1.dmp", at(1)}, {"a-0.70-5.dmp", at(5)}, {"a-0.70-3.dmp", at(3)},
        {"a-0.70-2.dmp", at(2)}, {"a-0.70-4.dmp", at(4)},
    };
    const auto gone = surplus(dumps, kKept);
    EXPECT_EQ(gone, (std::vector<fs::path>{"a-0.70-2.dmp", "a-0.70-1.dmp"}));
}

TEST(CrashDumps, ThreeOrFewerAreAllKept)
{
    EXPECT_TRUE(surplus({}, kKept).empty());
    EXPECT_TRUE(surplus({{"a.dmp", at(1)}, {"b.dmp", at(2)}, {"c.dmp", at(3)}}, kKept).empty());
}

TEST(CrashDumps, TheSameTimeIsDecidedByTheName)
{
    // Listed in either order, the same file goes.
    const auto one = surplus({{"x-1.dmp", at(7)}, {"x-2.dmp", at(7)}}, 1);
    const auto other = surplus({{"x-2.dmp", at(7)}, {"x-1.dmp", at(7)}}, 1);
    EXPECT_EQ(one, other);
    ASSERT_EQ(one.size(), 1U);
}

TEST(CrashDumps, PruningTouchesOnlyThisApplicationsDumps)
{
    const fs::path folder = fs::temp_directory_path() / "kaiwa_tst_crash_dumps";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto touch = [&](const char *name, int32_t minutes)
    {
        std::ofstream(folder / name) << "x";
        fs::last_write_time(folder / name, fs::file_time_type::clock::now() - std::chrono::minutes(minutes));
    };
    touch("KaiwaLens-0.70-a.dmp", 50);
    touch("KaiwaLens-0.70-b.dmp", 40);
    touch("KaiwaLens-0.70-c.dmp", 30);
    touch("KaiwaLens-0.70-d.dmp", 20);
    touch("KotobaBattle-0.70-a.dmp", 90); // another application's
    touch("KaiwaLens-notes.txt", 99);     // not a dump
    prune(folder, "KaiwaLens", kKept);
    EXPECT_FALSE(fs::exists(folder / "KaiwaLens-0.70-a.dmp"));
    EXPECT_TRUE(fs::exists(folder / "KaiwaLens-0.70-b.dmp"));
    EXPECT_TRUE(fs::exists(folder / "KaiwaLens-0.70-d.dmp"));
    EXPECT_TRUE(fs::exists(folder / "KotobaBattle-0.70-a.dmp"));
    EXPECT_TRUE(fs::exists(folder / "KaiwaLens-notes.txt"));
    fs::remove_all(folder);
}
