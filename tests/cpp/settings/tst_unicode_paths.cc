/**
 * @file tst_unicode_paths.cc
 * @brief A path with letters outside the system code page reaches the disk
 * as written (spec 027 T001, research R6).
 *
 * The folders KaiwaLens writes to live under the learner's account, and an
 * account can be named in Cyrillic or Japanese. Paths travel through the
 * program as UTF-8 std::string (Locations hands them over that way) and
 * reach the disk through narrow APIs: std::filesystem::path(std::string),
 * std::ofstream and std::ifstream (yaml-cpp's LoadFile is one), fopen, SQLite. On Windows a narrow path is read
 * in the process code page, which is not UTF-8 unless the program says so,
 * and a name the code page cannot hold lands as mojibake.
 *
 * Each case writes through the narrow API and then looks for the file by a
 * path built from UTF-8 itself (the char8_t constructor, which does not go
 * through the code page), so a file written under the wrong name fails it.
 */

#include <gtest/gtest.h>

#include <SQLiteCpp/SQLiteCpp.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace
{
namespace fs = std::filesystem;

std::string asString(std::u8string_view utf8)
{
    return {reinterpret_cast<const char *>(utf8.data()), utf8.size()};
}

/// A fresh folder under the temporary directory, named @p leaf (UTF-8).
class UnicodePath : public ::testing::TestWithParam<std::u8string_view>
{
  protected:
    void SetUp() override
    {
        root_ = fs::temp_directory_path() / (u8"kaiwa-unicode-" + std::u8string(GetParam()));
        std::error_code ec;
        fs::remove_all(root_, ec);
        fs::create_directories(root_ / GetParam());
        // What the program holds: the folder as a UTF-8 std::string.
        folder_ = asString((root_ / GetParam()).u8string());
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(root_, ec);
    }
    /// Where a file named @p name must be, found without the code page.
    [[nodiscard]] fs::path expected(std::u8string_view name) const
    {
        return root_ / GetParam() / name;
    }

    fs::path root_;
    std::string folder_;
};

TEST_P(UnicodePath, AFolderMadeFromANarrowPathHasItsName)
{
    fs::create_directories(fs::path(folder_ + "/sub"));
    EXPECT_TRUE(fs::is_directory(expected(u8"sub")));
}

TEST_P(UnicodePath, AnOfstreamWritesTheFileNamed)
{
    {
        std::ofstream out(folder_ + "/a.txt");
        out << "x";
    }
    EXPECT_TRUE(fs::exists(expected(u8"a.txt")));
}

TEST_P(UnicodePath, FopenWritesTheFileNamed)
{
    std::FILE *f = std::fopen((folder_ + "/b.txt").c_str(), "wb");
    ASSERT_NE(f, nullptr);
    (void)std::fputs("x", f); //-V575 ASSERT_NE above ends the test when it is null
    ASSERT_EQ(std::fclose(f), 0);
    EXPECT_TRUE(fs::exists(expected(u8"b.txt")));
}

TEST_P(UnicodePath, SqliteOpensTheDatabaseNamed)
{
    // SQLite takes UTF-8 file names by contract.
    {
        SQLite::Database db(folder_ + "/t.db3", SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        db.exec("CREATE TABLE t (v INTEGER); INSERT INTO t VALUES (7);");
    }
    EXPECT_TRUE(fs::exists(expected(u8"t.db3")));
    SQLite::Database db(folder_ + "/t.db3", SQLite::OPEN_READONLY);
    EXPECT_EQ(db.execAndGet("SELECT v FROM t").getInt(), 7);
}

TEST_P(UnicodePath, AnIfstreamReadsTheFileNamed)
{
    // How the settings are read: yaml-cpp's LoadFile opens an ifstream.
    {
        std::ofstream out(expected(u8"config.yml"));
        out << "language: ru\n";
    }
    std::ifstream in(folder_ + "/config.yml");
    std::string line;
    ASSERT_TRUE(std::getline(in, line));
    EXPECT_EQ(line, "language: ru");
}

INSTANTIATE_TEST_SUITE_P(
    AccountNames, UnicodePath,
    ::testing::Values(std::u8string_view(u8"\u041b\u0430\u0432\u0440\u0435\u043d\u0442\u0438\u0439"),
                      std::u8string_view(u8"\u65e5\u672c\u8a9e")),
    [](const ::testing::TestParamInfo<std::u8string_view> &param)
    { return param.index == 0 ? std::string("Cyrillic") : std::string("Japanese"); });

} // namespace
