/**
 * @file tst_pending_corpus.cc
 * @brief A staged corpus goes in at startup, and never beside a stale WAL.
 *
 * The field failure this pins (2026-09-23): the download replaced
 * corpus.db3 while KaiwaLens had it open. All 913,539,072 bytes landed
 * correctly - and every reader still saw an empty corpus, because the OLD
 * database's -wal and -shm were held by other connections and SQLite read
 * the new file through them. The fix stages the download and installs it
 * at the next start; these tests hold that install to the one rule that
 * matters: the old journals go with the old file, or nothing is installed.
 *
 * No network and no real corpus: every file here is written by the test.
 */

#include <gtest/gtest.h>

#include "dicts/published_corpus.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <filesystem>
#include <fstream>
#include <string>

using namespace DictManagement;

namespace
{
class PendingCorpusTest : public ::testing::Test
{
  protected:
    std::filesystem::path dir_;
    std::string corpus_;

    void SetUp() override
    {
        dir_ = std::filesystem::temp_directory_path() / "kaiwa_pending_corpus";
        std::filesystem::remove_all(dir_);
        std::filesystem::create_directories(dir_);
        corpus_ = (dir_ / "corpus.db3").string();
    }

    void TearDown() override
    {
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }

    /// A database holding one table named @p table, so a reader can tell
    /// which of two corpora it is looking at.
    static void writeDatabase(const std::string &path, const std::string &table)
    {
        SQLite::Database db(path, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        db.exec("CREATE TABLE \"" + table + "\"(id INTEGER PRIMARY KEY);");
        db.exec("INSERT INTO \"" + table + "\" DEFAULT VALUES;");
    }

    static bool hasTable(const std::string &path, const std::string &table)
    {
        SQLite::Database db(path, SQLite::OPEN_READONLY);
        SQLite::Statement q(db, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name=?;");
        q.bind(1, table);
        q.executeStep();
        return q.getColumn(0).getInt() == 1;
    }

    static void touch(const std::string &path, const std::string &content)
    {
        std::ofstream(path, std::ios::binary) << content;
    }
};
} // namespace

// ──────────────────────────────────────────────────────────────────────
// Nothing staged: nothing happens, and the caller can tell.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PendingCorpusTest, NothingStagedDoesNothing)
{
    writeDatabase(corpus_, "Old");

    const auto result = settleCorpusFiles(corpus_);

    EXPECT_FALSE(result.attempted);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(hasTable(corpus_, "Old")) << "the live corpus must be untouched when nothing is staged";
}

// ──────────────────────────────────────────────────────────────────────
// An unpack the previous process never finished is debris, staged corpus
// or not: nothing resumes one, and it can be 913 MB.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PendingCorpusTest, UnfinishedUnpackIsRemoved)
{
    writeDatabase(corpus_, "Old");
    touch(corpus_ + ".part", std::string(8192, 'p'));

    const auto result = settleCorpusFiles(corpus_);

    EXPECT_FALSE(result.attempted) << "nothing was staged";
    EXPECT_FALSE(std::filesystem::exists(corpus_ + ".part"));
    EXPECT_TRUE(hasTable(corpus_, "Old")) << "the live corpus is not debris";
}

// ──────────────────────────────────────────────────────────────────────
// The ordinary case: the staged corpus replaces the old one.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PendingCorpusTest, StagedCorpusReplacesTheOldOne)
{
    writeDatabase(corpus_, "Old");
    writeDatabase(pendingCorpusPath(corpus_), "KanjiElement");

    const auto result = settleCorpusFiles(corpus_);

    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_TRUE(hasTable(corpus_, "KanjiElement"));
    EXPECT_FALSE(hasTable(corpus_, "Old"));
    EXPECT_FALSE(std::filesystem::exists(pendingCorpusPath(corpus_))) << "the staged file is consumed";
}

// ──────────────────────────────────────────────────────────────────────
// THE regression. The old database's journals must not outlive it: a new
// corpus read through the old WAL comes out empty, which is precisely
// what the field saw. Leftover journals are written here as plain files -
// what a crashed or killed previous session leaves behind.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PendingCorpusTest, OldJournalsAreRemovedWithTheOldCorpus)
{
    writeDatabase(corpus_, "Old");
    touch(corpus_ + "-wal", std::string(4096, 'w'));
    touch(corpus_ + "-shm", std::string(32768, 's'));
    writeDatabase(pendingCorpusPath(corpus_), "KanjiElement");

    const auto result = settleCorpusFiles(corpus_);

    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_FALSE(std::filesystem::exists(corpus_ + "-wal")) << "a stale WAL beside the new corpus is the field bug";
    EXPECT_FALSE(std::filesystem::exists(corpus_ + "-shm"));
    EXPECT_TRUE(hasTable(corpus_, "KanjiElement")) << "the new corpus must READ as the new corpus, not only exist";
}

// ──────────────────────────────────────────────────────────────────────
// And when the old journals cannot be removed - something still holds
// the old database open - install NOTHING. Refusing costs one more
// restart; proceeding reproduces the empty corpus under a 100% bar.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PendingCorpusTest, HeldOldDatabaseRefusesAndKeepsTheDownload)
{
    writeDatabase(corpus_, "Old");
    writeDatabase(pendingCorpusPath(corpus_), "KanjiElement");

    // A live WAL-mode connection on the old corpus, with a read open:
    // exactly the kind of holder the running application has several of.
    SQLite::Database holder(corpus_, SQLite::OPEN_READWRITE);
    holder.exec("PRAGMA journal_mode=WAL;");
    holder.exec("INSERT INTO Old DEFAULT VALUES;");
    SQLite::Statement reading(holder, "SELECT * FROM Old;");
    reading.executeStep();

    // Short patience: the refusal is the point, and waiting the production
    // ten seconds for a holder that will never let go proves nothing more.
    const auto result = settleCorpusFiles(corpus_, std::chrono::milliseconds(300));

    EXPECT_TRUE(result.attempted);
    EXPECT_FALSE(result.ok) << "must not install while the old database is still held";
    EXPECT_FALSE(result.error.empty());
    EXPECT_TRUE(std::filesystem::exists(pendingCorpusPath(corpus_)))
        << "the verified download is kept for the next start, not thrown away";
}

// ──────────────────────────────────────────────────────────────────────
// The version the download recorded goes in with the staged corpus, and
// replaces the old corpus's record (2026-10-02: the app offers a newer
// published corpus by comparing against it).
// ──────────────────────────────────────────────────────────────────────
TEST_F(PendingCorpusTest, StagedVersionGoesInWithTheCorpus)
{
    writeDatabase(corpus_, "Old");
    touch(corpus_ + ".version", "20260925\n");
    writeDatabase(pendingCorpusPath(corpus_), "KanjiElement");
    touch(pendingCorpusPath(corpus_) + ".version", "20261002\n");

    ASSERT_TRUE(settleCorpusFiles(corpus_).ok);
    EXPECT_EQ(installedCorpusVersion(corpus_), "20261002");
    EXPECT_FALSE(std::filesystem::exists(pendingCorpusPath(corpus_) + ".version"));
}

TEST(PublishedCorpusVersion, NewerIsLaterAndUnknownIsOlder)
{
    EXPECT_TRUE(newerCorpusPublished("20260925", "20261002"));
    EXPECT_FALSE(newerCorpusPublished("20261002", "20261002"));
    EXPECT_FALSE(newerCorpusPublished("20261002", "20260925"));
    EXPECT_TRUE(newerCorpusPublished("", "20261002")) << "a corpus with no record is older";
    EXPECT_FALSE(newerCorpusPublished("20261002", "")) << "nothing published, nothing newer";
    // Since 2026-10-02 the version carries the time, so a second corpus the
    // same day is newer than the morning's.
    EXPECT_TRUE(newerCorpusPublished("20261002", "202610021730"));
    EXPECT_TRUE(newerCorpusPublished("202610021730", "202610031200"));
    EXPECT_FALSE(newerCorpusPublished("202610031200", "202610021730"));
    EXPECT_EQ(installedCorpusVersion("no/such/corpus.db3"), "");
}