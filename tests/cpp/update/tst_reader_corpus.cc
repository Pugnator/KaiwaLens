/**
 * @file tst_reader_corpus.cc
 * @brief A corpus is published once and downloaded by everybody, so the
 *        check that it is complete is the part that must not be wrong.
 *
 * makeReaderCorpus exists to produce the artifact KaiwaLens downloads
 * instead of compiling dictionaries. Its real job is the refusal: a corpus
 * published with UniDic missing hands every install a silently worse
 * tokenizer, looks like an application bug rather than a packaging
 * mistake, and costs another 277 MB download for everyone who already took
 * the broken one. The build machine having a dictionary switched off is an
 * ordinary thing to happen, so this is a mistake that WILL be made.
 *
 * No real corpus needed: every case below is a database this test writes.
 */

#include <gtest/gtest.h>

#include "dicts/published_corpus.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include "dicts/unidic_joins.hh"
#include "dicts/unidic_unknown.hh"

#include <filesystem>
#include <string>
#include <vector>

using namespace DictManagement;

namespace
{
/// Every table makeReaderCorpus insists on, in the order it reports them.
const std::vector<std::string> kTables = {
    "KanjiElement",
    "ReadElement",
    "GLOSS",
    "KanjiDict",
    "KanjiVG",
    "KanjiVG_stroke",
    "TatoebaJPNExamples",
    "TatoebaJPNENGLinks",
    "TatoebaIndices",
    "UniDic",
    "JLPT",
    "WordNetSynonyms",
    "ConjugatedForms",
    "UniDicContextGroup",
    "UniDicGroupCost",
    "UniDicExactCost",
    "UniDicUnknown",
};

/// The three joining tables of a corpus whose UniDic uses contexts 0 and 1
/// (spec 033), written as the import writes them.
void writeJoiningTables(SQLite::Database &db)
{
    WordJoins::Matrix m;
    m.rightContexts = 2;
    m.leftContexts = 2;
    m.costs = {0, 10, 20, 30};
    (void)WordJoins::write(db, WordJoins::derive(m, {"", "noun"}, {"", "noun"}, {0, 1}, {0, 1}, 1));
}

class ReaderCorpusTest : public ::testing::Test
{
  protected:
    std::filesystem::path dir_;

    void SetUp() override
    {
        dir_ = std::filesystem::temp_directory_path() / "kaiwa_reader_corpus";
        std::filesystem::remove_all(dir_);
        std::filesystem::create_directories(dir_);
    }

    void TearDown() override
    {
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }

    std::string path(const std::string &name) const
    {
        return (dir_ / name).string();
    }

    /// A corpus shaped like the real one: every required table, one row
    /// each, and UniDic carrying an accent mark.
    ///
    /// @param omit        a table to leave out entirely (an import that
    ///                    never ran)
    /// @param leaveEmpty  a table to create and not fill (an import that
    ///                    got as far as the schema and stopped)
    /// @param withAccent  false writes the UniDic row with accent_type
    ///                    empty: the pre-#341 corpus, which has the
    ///                    dictionary but not the pitch marks
    std::string writeCorpus(const std::string &name, const std::string &omit = {}, const std::string &leaveEmpty = {},
                            bool withAccent = true) const
    {
        const std::string file = path(name);
        SQLite::Database db(file, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        for (const auto &table : kTables)
        {
            if (table == omit)
            {
                continue;
            }
            if (table == "UniDic")
            {
                db.exec("CREATE TABLE UniDic(surface TEXT, left_id TEXT, right_id TEXT, accent_type TEXT);");
                if (table != leaveEmpty)
                {
                    db.exec(withAccent ? "INSERT INTO UniDic VALUES('\xe7\x8c\xab', '1', '1', '1');"
                                       : "INSERT INTO UniDic VALUES('\xe7\x8c\xab', '1', '1', '');");
                }
                continue;
            }
            if (table == "UniDicContextGroup")
            {
                // The three are written together, as the import writes them.
                writeJoiningTables(db);
                if (omit == "UniDicGroupCost" || omit == "UniDicExactCost")
                {
                    db.exec("DROP TABLE \"" + omit + "\";");
                }
                if (leaveEmpty == "UniDicContextGroup" || leaveEmpty == "UniDicGroupCost" ||
                    leaveEmpty == "UniDicExactCost")
                {
                    db.exec("DELETE FROM \"" + leaveEmpty + "\";");
                }
                continue;
            }
            if (table == "UniDicGroupCost" || table == "UniDicExactCost")
            {
                continue;
            }
            if (table == "UniDicUnknown")
            {
                // As the import writes it (spec 034), in contexts 0 and 1.
                (void)UnknownWords::write(db, table == leaveEmpty
                                                  ? std::vector<UnknownWords::Row>{}
                                                  : std::vector<UnknownWords::Row>{{"KATAKANA", 1, 1, 5001, "名詞"}});
                continue;
            }
            db.exec("CREATE TABLE \"" + table + "\"(id INTEGER PRIMARY KEY, value TEXT);");
            if (table != leaveEmpty)
            {
                db.exec("INSERT INTO \"" + table + "\"(value) VALUES('x');");
            }
        }
        return file;
    }
};

bool listed(const std::vector<std::string> &missing, const std::string &needle)
{
    for (const auto &entry : missing)
    {
        if (entry.find(needle) != std::string::npos)
        {
            return true;
        }
    }
    return false;
}
} // namespace

// ──────────────────────────────────────────────────────────────────────
// The happy path: a complete corpus copies, and the copy is a database.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ReaderCorpusTest, CompleteCorpusIsPublished)
{
    const std::string source = writeCorpus("complete.db3");
    const std::string dest = path("out.db3");

    const auto result = makeReaderCorpus(source, dest);

    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_TRUE(result.missing.empty());
    ASSERT_TRUE(std::filesystem::exists(dest));
    EXPECT_GT(result.outputBytes, 0u);

    // Readable, and carrying the rows - not merely a file of the right size.
    SQLite::Database out(dest, SQLite::OPEN_READONLY);
    EXPECT_EQ(out.execAndGet("SELECT COUNT(*) FROM UniDic;").getInt(), 1);
    EXPECT_EQ(out.execAndGet("SELECT COUNT(*) FROM GLOSS;").getInt(), 1);

    // user_version stays where it was. The game corpus marks itself curated
    // (1000+) so the reader's index self-healing leaves its trimming alone;
    // this corpus IS the untrimmed shape, and healing is what should happen
    // to it when a later version adds an index.
    EXPECT_LT(out.execAndGet("PRAGMA user_version;").getInt(), 1000);
}

// ──────────────────────────────────────────────────────────────────────
// Spec 033 T008: joining tables that do not fit are refused, with the reason.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ReaderCorpusTest, JoiningTablesAreChecked)
{
    const std::string source = writeCorpus("bad_joins.db3");
    {
        SQLite::Database db(source, SQLite::OPEN_READWRITE);
        db.exec("UPDATE UniDicGroupCost SET costs = x'0000';");
    }
    const std::string dest = path("out.db3");
    const auto result = makeReaderCorpus(source, dest);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("joining"), std::string::npos) << result.error;
    EXPECT_FALSE(std::filesystem::exists(dest));

    // And contexts the tables do not group.
    const std::string wide = writeCorpus("wide_ids.db3");
    {
        SQLite::Database db(wide, SQLite::OPEN_READWRITE);
        db.exec("UPDATE UniDic SET left_id = '7';");
    }
    const auto widened = makeReaderCorpus(wide, dest);
    EXPECT_FALSE(widened.ok);
    EXPECT_NE(widened.error.find("contexts"), std::string::npos) << widened.error;
}

// ──────────────────────────────────────────────────────────────────────
// Spec 034 T013: the unknown words are required, and must join through the
// corpus's joining tables.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ReaderCorpusTest, UnknownTableIsChecked)
{
    const std::string dest = path("out.db3");
    const auto without = makeReaderCorpus(writeCorpus("no_unknown.db3", "UniDicUnknown"), dest);
    EXPECT_FALSE(without.ok);
    EXPECT_TRUE(listed(without.missing, "unknown words"));

    const std::string wide = writeCorpus("wide_unknown.db3");
    {
        SQLite::Database db(wide, SQLite::OPEN_READWRITE);
        db.exec("UPDATE UniDicUnknown SET right_id = 9;");
    }
    const auto widened = makeReaderCorpus(wide, dest);
    EXPECT_FALSE(widened.ok);
    EXPECT_NE(widened.error.find("unknown words"), std::string::npos) << widened.error;
    EXPECT_FALSE(std::filesystem::exists(dest));
}

// ──────────────────────────────────────────────────────────────────────
// A dictionary that was never imported.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ReaderCorpusTest, MissingTableRefusesAndWritesNothing)
{
    const std::string source = writeCorpus("no_unidic.db3", "UniDic");
    const std::string dest = path("out.db3");

    const auto result = makeReaderCorpus(source, dest);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(listed(result.missing, "UniDic")) << "the refusal must name what is absent";
    EXPECT_FALSE(result.error.empty());
    // Nothing written at all: a half-published corpus that a release script
    // then gzips and uploads is the failure this refusal exists to prevent.
    EXPECT_FALSE(std::filesystem::exists(dest));
}

// ──────────────────────────────────────────────────────────────────────
// The schema without the data. This is the case a "does the table exist"
// check passes and a user notices instead.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ReaderCorpusTest, EmptyTableCountsAsMissing)
{
    const std::string source = writeCorpus("empty_kanjivg.db3", {}, "KanjiVG");
    const std::string dest = path("out.db3");

    const auto result = makeReaderCorpus(source, dest);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(listed(result.missing, "KanjiVG"));
    EXPECT_FALSE(std::filesystem::exists(dest));
}

// ──────────────────────────────────────────────────────────────────────
// UniDic present, pitch accent not. Reported separately because the fix
// differs: the dictionary is there, it is the re-import that is owed.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ReaderCorpusTest, UniDicWithoutAccentMarksIsRefused)
{
    const std::string source = writeCorpus("no_accent.db3", {}, {}, false);
    const std::string dest = path("out.db3");

    const auto result = makeReaderCorpus(source, dest);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(listed(result.missing, "accent")) << "must distinguish absent marks from an absent UniDic";
    EXPECT_FALSE(listed(result.missing, "UniDic (word segmentation)"))
        << "UniDic itself is present; saying otherwise sends the fix in the wrong direction";
}

// ──────────────────────────────────────────────────────────────────────
// A source that is not there at all.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ReaderCorpusTest, AbsentSourceIsAnError)
{
    const auto result = makeReaderCorpus(path("nothing_here.db3"), path("out.db3"));

    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.error.find("not found"), std::string::npos);
}
