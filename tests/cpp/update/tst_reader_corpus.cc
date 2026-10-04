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

#include "dicts/engine_tables.hh"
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
    "EngineTables",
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
    /// each, UniDic carrying an accent mark, and the engine tables derived
    /// from its dictionaries (spec 038).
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
                // The columns the engine tables are read from, too. Rowid 2
                // with no row 1: a copy that renumbered the rows (a plain
                // VACUUM does, of a table without an index) would leave the
                // engine tables naming rows that are not there.
                db.exec("CREATE TABLE UniDic(ID INT, surface TEXT, left_id TEXT, right_id TEXT, cost TEXT, "
                        "POS1 TEXT, conjugation_type TEXT, conjugation_form TEXT, lemma_reading TEXT, lemma TEXT, "
                        "accent_type TEXT);");
                if (table != leaveEmpty)
                {
                    db.exec(std::string("INSERT INTO UniDic(rowid, ID, surface, left_id, right_id, cost, POS1, "
                                        "lemma_reading, lemma, accent_type) VALUES(2, 1, '\xe7\x8c\xab', '1', '1', "
                                        "'5000', 'noun', 'neko', '\xe7\x8c\xab', ") +
                            (withAccent ? "'1');" : "'');"));
                }
                continue;
            }
            if (table == "KanjiElement" || table == "ReadElement")
            {
                // JMdict's forms, as the engine tables read them.
                const bool kanji = table == "KanjiElement";
                db.exec("CREATE TABLE \"" + table + "\"(ID INT, entry_id TEXT, " + (kanji ? "keb" : "reb") + " TEXT, " +
                        (kanji ? "ke_inf" : "re_inf") + " TEXT, " + (kanji ? "ke_pri" : "re_pri") + " TEXT);");
                if (table != leaveEmpty)
                {
                    db.exec("INSERT INTO \"" + table + "\"(rowid, ID, entry_id, " + (kanji ? "keb" : "reb") +
                            ") VALUES(2, 1, '1000', '" + (kanji ? "\xe7\x8c\xab" : "\xe3\x81\xad\xe3\x81\x93") + "');");
                }
                continue;
            }
            if (table == "EngineTables")
            {
                // Derived last, from the dictionaries above, as the imports
                // derive them. Not when one of them is missing: there is
                // nothing to derive from, and the corpus lacks the tables too.
                std::string why;
                if (DictManagement::EngineTables::derive(db, why) && table == leaveEmpty)
                {
                    db.exec("DELETE FROM EngineTables;");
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
                std::vector<UnknownWords::Row> rows;
                if (table != leaveEmpty)
                {
                    rows.push_back({"KATAKANA", 1, 1, 5001, "名詞"});
                }
                (void)UnknownWords::write(db, rows);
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
// Spec 038 T009: the engine's tables are published with the corpus, and they
// are the corpus's own: every install takes them as they are.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ReaderCorpusTest, CarriesTheEngineTables)
{
    const std::string dest = path("out.db3");
    const auto result = makeReaderCorpus(writeCorpus("complete.db3"), dest);
    ASSERT_TRUE(result.ok) << result.error;
    SQLite::Database out(dest, SQLite::OPEN_READONLY);
    EXPECT_EQ(out.execAndGet("SELECT COUNT(*) FROM EngineTables;").getInt(), 3);
    // Usable where they land: the copy keeps the rowids the manifest names.
    EXPECT_EQ(EngineTables::whyUnusable(out), "");

    const std::string refusedDest = path("refused.db3");
    const auto without = makeReaderCorpus(writeCorpus("no_tables.db3", "EngineTables"), refusedDest);
    EXPECT_FALSE(without.ok);
    EXPECT_TRUE(listed(without.missing, "engine tables"));

    // Tables derived before the dictionary changed are not this corpus's.
    const std::string stale = writeCorpus("stale.db3");
    {
        SQLite::Database db(stale, SQLite::OPEN_READWRITE);
        db.exec("INSERT INTO KanjiElement(ID, entry_id, keb) VALUES(2, '2000', '\xe7\x8a\xac');");
    }
    const auto refused = makeReaderCorpus(stale, refusedDest);
    EXPECT_FALSE(refused.ok);
    EXPECT_NE(refused.error.find("engine tables"), std::string::npos) << refused.error;
    EXPECT_FALSE(std::filesystem::exists(refusedDest));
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
