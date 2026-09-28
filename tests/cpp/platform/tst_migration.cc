/**
 * @file tst_migration.cc
 * @brief Moving a learner's files out of the old install folder (spec 027
 * T019, FR-008/FR-009, research R5, data-model.md "MoveRecord").
 *
 * Real folders under the temporary directory, the old one named in Japanese:
 * the move is file-system work, and a learner's account folder is often not
 * named in the Latin alphabet (T001).
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/locations.hpp"
#include "kaiwa/platform/migration.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

using namespace Kaiwa::Platform;
using namespace Kaiwa::Platform::Migration;
namespace fs = std::filesystem;

namespace
{
std::string read(const fs::path &file)
{
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void put(const fs::path &file, const std::string &text)
{
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

class MigrationTest : public ::testing::Test
{
  protected:
    fs::path root_ = fs::temp_directory_path() / "kaiwa_tst_migration";
    fs::path legacy_ = root_ / fs::path(u8"\u65e5\u672c\u8a9e") / "KaiwaLens";
    fs::path roaming_ = root_ / "Roaming" / "KaiwaLens";
    fs::path local_ = root_ / "Local" / "KaiwaLens";
    fs::path record_ = local_ / "migration.json";

    void SetUp() override
    {
        fs::remove_all(root_);
        // What an old-layout install folder holds.
        put(legacy_ / "db" / "corpus.db3", "the dictionary");
        put(legacy_ / "db" / "userdict.db3", "my words");
        put(legacy_ / "db" / "unidic-mecab" / "sys.dic", "unidic");
        put(legacy_ / "matchlog" / "2026-09-20.txt", "a match");
        put(legacy_ / "learn_progress.txt", "met");
        put(legacy_ / "imgui.ini", "[Window]");
        put(legacy_ / "config.yml", "ui: {}");
        put(legacy_ / "log.txt", "old log");
        put(legacy_ / "metrics.txt", "old metrics");
        put(legacy_ / "updates" / "KaiwaLensInstaller-0.60.exe", "installer");
        put(legacy_ / "Dump" / "kaiwa_app.exe.1234.dmp", "dump");
        put(legacy_ / "kaiwa_app.exe", "program");
        put(legacy_ / "models" / "ppocr" / "models_version.txt", "ppocrv5-mobile-r1");
        put(legacy_ / "models" / "ppocr" / "det.onnx", "model");
    }

    void TearDown() override
    {
        Locations::setPending({}, {});
        fs::remove_all(root_);
    }

    Targets targets() const
    {
        return [this](LocationRole role) { return role == LocationRole::Config ? roaming_ : local_; };
    }

    static std::set<std::string> names(const Plan &p)
    {
        std::set<std::string> out;
        for (const auto &item : p.items)
        {
            out.insert(item.relative.generic_string());
        }
        return out;
    }
};
} // namespace

TEST_F(MigrationTest, ThePlanTakesTheLearnersFilesAndNothingElse)
{
    const Plan p = plan(legacy_, targets(), "ppocrv5-mobile-r1");
    EXPECT_EQ(names(p),
              (std::set<std::string>{"config.yml", "db/corpus.db3", "db/unidic-mecab/sys.dic", "db/userdict.db3",
                                     "imgui.ini", "learn_progress.txt", "matchlog/2026-09-20.txt"}))
        << "never the logs, updates/, Dump/, the program, or models the program ships";
    for (const auto &item : p.items)
    {
        const fs::path home = item.relative == "config.yml" ? roaming_ : local_;
        EXPECT_EQ(item.target, home / item.relative);
    }
}

TEST_F(MigrationTest, ANewerDownloadedModelBundleMovesToo)
{
    put(legacy_ / "models" / "ppocr" / "models_version.txt", "ppocrv5-mobile-r2");
    const auto moved = names(plan(legacy_, targets(), "ppocrv5-mobile-r1"));
    EXPECT_TRUE(moved.contains("models/ppocr/det.onnx"));
    EXPECT_TRUE(moved.contains("models/ppocr/models_version.txt"));
}

TEST(MigrationStamps, OnlyAHigherRevisionOfTheSameBundleIsNewer)
{
    EXPECT_TRUE(isNewerModelStamp("ppocrv5-mobile-r2", "ppocrv5-mobile-r1"));
    EXPECT_TRUE(isNewerModelStamp("ppocrv5-mobile-r10", "ppocrv5-mobile-r9"));
    EXPECT_FALSE(isNewerModelStamp("ppocrv5-mobile-r1", "ppocrv5-mobile-r1"));
    EXPECT_FALSE(isNewerModelStamp("ppocrv5-mobile-r1", "ppocrv5-mobile-r2"));
    EXPECT_FALSE(isNewerModelStamp("ppocrv6-server-r5", "ppocrv5-mobile-r1")) << "another bundle";
    EXPECT_FALSE(isNewerModelStamp("", "ppocrv5-mobile-r1"));
    EXPECT_FALSE(isNewerModelStamp("custom", "ppocrv5-mobile-r1"));
    EXPECT_FALSE(isNewerModelStamp("ppocrv5-mobile-rx", "ppocrv5-mobile-r1"));
}

TEST_F(MigrationTest, SettingsAlreadyInTheirFolderStay)
{
    // The usual case: the old program folder was %APPDATA%\KaiwaLens,
    // where the settings belong now (research R3).
    const Targets same = [this](LocationRole role) { return role == LocationRole::Config ? legacy_ : local_; };
    EXPECT_FALSE(names(plan(legacy_, same, "ppocrv5-mobile-r1")).contains("config.yml"));
}

TEST_F(MigrationTest, ARunMovesEverythingAndSaysSo)
{
    const Plan p = plan(legacy_, targets(), "ppocrv5-mobile-r1");
    const Result r = run(p, record_);
    EXPECT_EQ(r.moved, 7);
    EXPECT_EQ(r.pending, 0);
    EXPECT_TRUE(r.finished);
    EXPECT_TRUE(r.announce);
    EXPECT_EQ(r.steps.size(), 7U);
    EXPECT_EQ(read(local_ / "db" / "corpus.db3"), "the dictionary");
    EXPECT_EQ(read(local_ / "db" / "userdict.db3"), "my words");
    EXPECT_EQ(read(roaming_ / "config.yml"), "ui: {}");
    EXPECT_FALSE(fs::exists(legacy_ / "db" / "corpus.db3"));
    EXPECT_FALSE(fs::exists(legacy_ / "config.yml"));
    EXPECT_TRUE(fs::exists(legacy_ / "log.txt")) << "not the learner's; the old uninstaller's to remove";
    const std::string rec = read(record_);
    EXPECT_NE(rec.find("\"state\": \"done\""), std::string::npos) << rec;
}

TEST_F(MigrationTest, AFileThatCannotMoveStaysAndIsTriedAgain)
{
    // Something already named like the target's folder: nothing can go in.
    put(local_ / "db", "not a folder");
    const Plan p = plan(legacy_, targets(), "ppocrv5-mobile-r1");
    const Result first = run(p, record_);
    EXPECT_EQ(first.pending, 3) << "db/corpus.db3, db/unidic-mecab/sys.dic, db/userdict.db3";
    EXPECT_FALSE(first.finished);
    EXPECT_FALSE(first.announce) << "not while anything is left";
    EXPECT_EQ(first.reasons.size(), 3U);
    EXPECT_EQ(read(legacy_ / "db" / "corpus.db3"), "the dictionary") << "nothing deleted that was not copied";
    EXPECT_NE(read(record_).find("\"state\": \"pending\""), std::string::npos);

    fs::remove(local_ / "db");
    const Result second = run(plan(legacy_, targets(), "ppocrv5-mobile-r1"), record_);
    EXPECT_EQ(second.pending, 0);
    EXPECT_TRUE(second.finished);
    EXPECT_TRUE(second.announce);
    EXPECT_EQ(read(local_ / "db" / "corpus.db3"), "the dictionary");
    EXPECT_FALSE(fs::exists(legacy_ / "db" / "corpus.db3"));
}

#ifdef _WIN32
TEST_F(MigrationTest, AFileHeldOpenIsCopiedAndVerifiedButNotDeletedUntilItIsFree)
{
    // An open handle without delete sharing (what the C runtime gives a
    // stream): the rename fails, so the copy path runs. The copy is checked
    // and put in place; the original cannot be deleted while it is open, so
    // it stays, and the next start removes it once it is the same file.
    const Plan p = plan(legacy_, targets(), "ppocrv5-mobile-r1");
    {
        std::ifstream held(legacy_ / "db" / "userdict.db3", std::ios::binary);
        ASSERT_TRUE(held.is_open());
        const Result first = run(p, record_);
        EXPECT_EQ(first.pending, 1);
        ASSERT_EQ(first.reasons.size(), 1U);
        EXPECT_NE(first.reasons[0].find("db/userdict.db3"), std::string::npos) << first.reasons[0];
        EXPECT_EQ(read(local_ / "db" / "userdict.db3"), "my words") << "the verified copy is in place";
        EXPECT_TRUE(fs::exists(legacy_ / "db" / "userdict.db3")) << "and the original is not gone yet";
        EXPECT_FALSE(fs::exists(local_ / "db" / "userdict.db3.part"));
    }
    const Result second = run(plan(legacy_, targets(), "ppocrv5-mobile-r1"), record_);
    EXPECT_EQ(second.pending, 0);
    EXPECT_TRUE(second.announce);
    EXPECT_FALSE(fs::exists(legacy_ / "db" / "userdict.db3"));
    EXPECT_EQ(read(local_ / "db" / "userdict.db3"), "my words");
}
#endif

TEST_F(MigrationTest, AFileAlreadyAtTheTargetIsNeverOverwritten)
{
    put(local_ / "learn_progress.txt", "met since the update");
    const Result r = run(plan(legacy_, targets(), "ppocrv5-mobile-r1"), record_);
    EXPECT_EQ(r.pending, 0);
    EXPECT_EQ(read(local_ / "learn_progress.txt"), "met since the update");
    EXPECT_EQ(read(local_ / "learn_progress.txt.from-old-install"), "met");
    EXPECT_FALSE(fs::exists(legacy_ / "learn_progress.txt"));
}

TEST_F(MigrationTest, AnInterruptedMoveFinishesWithoutCopyingAgain)
{
    // The copy was put in place, and then the program stopped.
    put(local_ / "db" / "corpus.db3", "the dictionary");
    const Result r = run(plan(legacy_, targets(), "ppocrv5-mobile-r1"), record_);
    EXPECT_EQ(r.pending, 0);
    EXPECT_FALSE(fs::exists(legacy_ / "db" / "corpus.db3"));
    EXPECT_FALSE(fs::exists(local_ / "db" / "corpus.db3.from-old-install")) << "the same file, not a conflict";
}

TEST_F(MigrationTest, PendingFilesAreReadFromTheOldFolder)
{
    Locations::setPending(legacy_, {"db/corpus.db3"});
    EXPECT_EQ(Locations::readable("db/corpus.db3"), legacy_ / "db/corpus.db3");
    EXPECT_EQ(Locations::readable("db/../db/corpus.db3"), legacy_ / "db/../db/corpus.db3") << "however it is spelt";
    EXPECT_NE(Locations::readable("db/userdict.db3"), legacy_ / "db/userdict.db3");
    Locations::setPending({}, {});
    EXPECT_NE(Locations::readable("db/corpus.db3"), legacy_ / "db/corpus.db3");
}

TEST_F(MigrationTest, TheNoteIsDueExactlyOnce)
{
    EXPECT_TRUE(run(plan(legacy_, targets(), "ppocrv5-mobile-r1"), record_).announce);
    EXPECT_FALSE(run(plan(legacy_, targets(), "ppocrv5-mobile-r1"), record_).announce);
    EXPECT_FALSE(run(plan(legacy_, targets(), "ppocrv5-mobile-r1"), record_).announce);
}

TEST_F(MigrationTest, NothingToMoveWritesNoRecord)
{
    fs::remove_all(legacy_);
    const Result r = run(plan(legacy_, targets(), "ppocrv5-mobile-r1"), record_);
    EXPECT_TRUE(r.finished);
    EXPECT_FALSE(r.announce);
    EXPECT_FALSE(fs::exists(record_));
}
