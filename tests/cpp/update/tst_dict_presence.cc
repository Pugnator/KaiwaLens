/**
 * @file tst_dict_presence.cc
 * @brief "Is this dictionary installed?" must not answer "no" to a question
 *        it could not ask (#383).
 *
 * `updateDictionaryDetailed()` treats "up to date by date, but absent from
 * the corpus" as a reason to import anyway — right, and the fix for a
 * rebuilt corpus that silently lost a dictionary. But the absence check used
 * to start from "empty" and stay there on ANY SQLite error, logged at DEBUG.
 * So a corpus that was merely unreadable at that moment looked identical to
 * one holding nothing, and the updater re-downloaded hundreds of megabytes
 * with no visible reason. That is the repeated KanjiVG download in #383.
 *
 * No corpus needed: both cases are a file this test writes itself.
 */

#include <gtest/gtest.h>

#include "dicts/dict_mgmt.hh"
#include "settings/manager.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

using namespace DictManagement;

namespace
{
class DictPresenceTest : public ::testing::Test
{
  protected:
    std::filesystem::path dir_;
    std::string previousCorpus_;

    void SetUp() override
    {
        previousCorpus_ = Settings::getMainDatabasePath();
        dir_ = std::filesystem::temp_directory_path() / "kaiwa_dict_presence";
        std::filesystem::create_directories(dir_);
    }

    void TearDown() override
    {
        Settings::setDatabasePathOverrides(previousCorpus_, "");
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }

    /// A real SQLite database with none of the dictionary tables in it.
    std::string emptyCorpus()
    {
        const auto p = (dir_ / "empty.db3").string();
        std::filesystem::remove(p);
        SQLite::Database db(p, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        db.exec("CREATE TABLE something_else (id INTEGER)");
        return p;
    }

    /// A file that is not a database at all, so opening it throws something
    /// other than "no such table".
    std::string unreadableCorpus()
    {
        const auto p = (dir_ / "garbage.db3").string();
        std::ofstream out(p, std::ios::binary | std::ios::trunc);
        out << "this is not a sqlite database, it is a sentence";
        return p;
    }
};
} // namespace

TEST_F(DictPresenceTest, MissingTablesMeanTheDictionaryIsAbsent)
{
    Settings::setDatabasePathOverrides(emptyCorpus(), "");

    // "no such table" is the honest empty: the updater SHOULD import.
    EXPECT_TRUE(isKanjiVGEmpty());
    EXPECT_TRUE(isJmDictEmpty());
    EXPECT_TRUE(isUniDicEmpty());
}

TEST_F(DictPresenceTest, AnUnreadableCorpusIsNotAnEmptyOne)
{
    Settings::setDatabasePathOverrides(unreadableCorpus(), "");

    // The question could not be asked. Answering "empty" here is what sent
    // the updater after a dictionary that may well be installed — so the
    // answer is "present", and `last_update` stays the authority.
    EXPECT_FALSE(isKanjiVGEmpty()) << "an unreadable corpus must not look empty";
    EXPECT_FALSE(isJmDictEmpty()) << "an unreadable corpus must not look empty";
}

// A corpus held for a moment by another connection - the application
// creating it on a first run - is waited for, not answered "present": the
// answer decides whether the first-run screen offers the dictionaries, and
// it is kept. Seen on a clean Ubuntu 26.04 install of 0.70.52: all four
// checks met "database is locked", and no dictionaries were offered.
TEST_F(DictPresenceTest, AMomentaryLockIsWaitedFor)
{
    const std::string path = emptyCorpus();
    Settings::setDatabasePathOverrides(path, "");

    SQLite::Database writer(path, SQLite::OPEN_READWRITE);
    writer.exec("BEGIN EXCLUSIVE");
    std::thread release(
        [&writer]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            writer.exec("COMMIT");
        });
    const bool empty = isJmDictEmpty();
    release.join();
    EXPECT_TRUE(empty) << "a corpus locked for 300 ms was answered as holding JMdict";
}

TEST_F(DictPresenceTest, NoCorpusFileAtAllIsEmpty)
{
    // Nothing to read and nothing to protect: this one really is absent.
    Settings::setDatabasePathOverrides((dir_ / "does-not-exist.db3").string(), "");
    EXPECT_TRUE(isKanjiVGEmpty());
}
