/**
 * @file tst_corpus_indexes.cc
 * @brief The corpus answers the queries it is asked through an index.
 *
 * TatoebaIndices is JMdict's words as each Tatoeba sentence uses them: the
 * stored split of a sentence into words (spec 012 A002). Ranking examples
 * by what the learner knows reads a sentence's words by its id, so that
 * lookup must not scan 1.17 million rows (spec 032 T057).
 *
 * Corpus-backed: skips without Tatoeba.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "dict_search.hh"
#include "dicts/corpus_base.hh"
#include "dicts/tatoeba_substring.hh"
#include "settings/manager.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <filesystem>
#include <memory>
#include <vector>
#include <string>

TEST(CorpusIndexes, TatoebaWordsBySentenceIsIndexed)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Tatoeba);
    // Opening the corpus is what builds a missing index (ensureIndexes).
    {
        const auto search = std::make_unique<Search::DictSearch>();
        ASSERT_NE(search->jmdict, nullptr);
    }
    SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
    SQLite::Statement plan(db,
                           "EXPLAIN QUERY PLAN SELECT plain_form, reading FROM TatoebaIndices WHERE TatoebaID = 1;");
    std::string details;
    while (plan.executeStep())
    {
        details += plan.getColumn(3).getString() + "\n";
    }
    EXPECT_NE(details.find("idx_tatoeba_indices_tatoebaid"), std::string::npos) << details;
}

TEST(CorpusIndexes, TatoebaExactSentencePreservesMatchingAndLifecycle)
{
    Nihongo::CorpusAccessPoint corpus(":memory:");
    auto db = corpus.getDatabase();
    db->exec("PRAGMA user_version=2;"
             "CREATE TABLE TatoebaJPNExamples(ID INTEGER,example TEXT);"
             "CREATE TABLE TatoebaJPNENGLinks(JPNID TEXT,ENGID TEXT);"
             "INSERT INTO TatoebaJPNExamples VALUES(1,'same'),(2,'same'),(3,'same'),(4,'same'),(5,'same'),"
             "(6,'unlinked'),(7,'AbC_50%'),(8,'abc_50%'),(9,''),(10,NULL),(1,'same');"
             "INSERT INTO TatoebaJPNENGLinks VALUES('01','11'),('1e0','12'),('+2','13'),(' 3 ','14'),"
             "('4.0','15'),('5x','16'),('5','17'),('5','17'),('7','18'),('8','19'),('9','20'),(NULL,'21');");
    Search::DictSearch::TATOEBA consumer(&corpus);
    auto parity = [&]()
    {
        for (const std::string text : {"same", "unlinked", "missing", "AbC_50%", "abc_50%", "changed", "bad"})
        {
            SQLite::Statement old(*db, "SELECT ID FROM TatoebaJPNExamples WHERE example=? "
                                       "AND ID IN (SELECT JPNID FROM TatoebaJPNENGLinks) ORDER BY ID;");
            old.bind(1, text);
            std::vector<uint32_t> expected;
            while (old.executeStep())
            {
                expected.push_back(old.getColumn(0).getUInt());
            }
            EXPECT_EQ(consumer.translated_examples_exactly(text), expected) << text;
        }
        EXPECT_TRUE(consumer.translated_examples_exactly("").empty());
    };
    parity();
    corpus.ensureIndexes();
    ASSERT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    EXPECT_EQ(consumer.translated_examples_exactly("same"), (std::vector<uint32_t>{1, 1, 2, 3, 4, 5}));
    parity();
    // Text/link edits and deletes update ordinary B-trees immediately.
    for (const auto &sql :
         {"UPDATE TatoebaJPNExamples SET example='changed' WHERE ID=1;",
          "DELETE FROM TatoebaJPNENGLinks WHERE JPNID='5';", "INSERT INTO TatoebaJPNENGLinks VALUES('5','22');",
          "INSERT INTO TatoebaJPNExamples VALUES(11,'same');", "INSERT INTO TatoebaJPNENGLinks VALUES('11','23');",
          "DELETE FROM TatoebaJPNExamples WHERE ID=11;"})
    {
        db->exec(sql);
        EXPECT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
        parity();
    }
    db->exec("BEGIN; UPDATE TatoebaJPNExamples SET ID='bad-id',example='bad' WHERE rowid=1;"
             "INSERT INTO TatoebaJPNENGLinks VALUES('bad-id','24');");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    parity();
    db->exec("ROLLBACK;");
    EXPECT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    parity();
    db->exec("INSERT OR REPLACE INTO TatoebaJPNExamples(rowid,ID,example) VALUES(1,'bad-id','bad');"
             "INSERT INTO TatoebaJPNENGLinks VALUES('bad-id','24');");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    corpus.ensureIndexes();
    EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    parity();
    db->exec("DELETE FROM TatoebaJPNExamples WHERE ID='bad-id';");
    corpus.ensureIndexes();
    EXPECT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    for (const auto &sql :
         {"DROP INDEX idx_tatoeba_jpnexamples_exact;", "DROP INDEX idx_tatoeba_jpnenglinks_jpnid_numeric;",
          "DROP TRIGGER TatoebaJPNExact_update;"})
    {
        db->exec(sql);
        EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
        parity();
        corpus.ensureIndexes();
        EXPECT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    }
    db->exec("DROP TABLE TatoebaSubstringState; CREATE TABLE TatoebaSubstringState(incompatible TEXT);");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    parity(); // Incompatible optional metadata must not hide valid matches.
    db->exec("DROP TABLE TatoebaSubstringState;");
    corpus.ensureIndexes();
    EXPECT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    db->exec("DROP TABLE TatoebaJPNExamples; CREATE TABLE TatoebaJPNExamples(ID TEXT,example TEXT);"
             "INSERT INTO TatoebaJPNExamples VALUES('01','same'),('1','same'),('1e0','same');");
    corpus.ensureIndexes();
    EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    parity();
    db->exec("PRAGMA user_version=1000;");
    corpus.ensureIndexes();
    EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    parity();
}

TEST(CorpusIndexes, TatoebaExactSentenceRealCorpusParityAndTiming)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Tatoeba);
    Nihongo::CorpusAccessPoint corpus;
    const auto start = std::chrono::steady_clock::now();
    corpus.ensureIndexes();
    std::cout << "[EXACT] ensureIndexes ms="
              << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << "\n";
    auto db = corpus.getDatabase();
    Search::DictSearch::TATOEBA consumer(&corpus);
    ASSERT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    std::vector<std::string> texts{"audit-no-such-sentence"};
    SQLite::Statement sample(*db, "SELECT example FROM TatoebaJPNExamples "
                                  "WHERE ID IN (SELECT JPNID FROM TatoebaJPNENGLinks) LIMIT 4 OFFSET 10000;");
    while (sample.executeStep())
    {
        texts.push_back(sample.getColumn(0).getString());
    }
    ASSERT_EQ(texts.size(), 5U);
    for (const auto &text : texts)
    {
        SQLite::Statement old(*db, "SELECT ID FROM TatoebaJPNExamples INDEXED BY idx_tatoeba_jpnexamples_id "
                                   "WHERE example=? AND ID IN (SELECT JPNID FROM TatoebaJPNENGLinks) ORDER BY ID;");
        std::vector<double> before, after;
        std::vector<uint32_t> expected;
        for (int round = 0; round < 7; ++round)
        {
            for (int position = 0; position < 2; ++position)
            {
                const bool fast = (round + position) % 2 == 1;
                const auto started = std::chrono::steady_clock::now();
                std::vector<uint32_t> rows;
                if (fast)
                {
                    rows = consumer.translated_examples_exactly(text);
                }
                else
                {
                    old.reset();
                    old.bind(1, text);
                    while (old.executeStep())
                    {
                        rows.push_back(old.getColumn(0).getUInt());
                    }
                }
                (fast ? after : before)
                    .push_back(
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
                if (round == 0 && position == 0)
                {
                    expected = rows;
                }
                ASSERT_EQ(expected, rows);
            }
        }
        std::sort(before.begin(), before.end());
        std::sort(after.begin(), after.end());
        std::cout << "[EXACT] rows=" << expected.size() << " scan p50/p95=" << before[3] << "/" << before[6]
                  << " consumer p50/p95=" << after[3] << "/" << after[6] << "\n";
    }
    SQLite::Statement plan(*db, std::string("EXPLAIN QUERY PLAN ") + Nihongo::TatoebaSubstring::exactSentenceSQL(*db));
    plan.bind(1, texts.back());
    std::string details;
    while (plan.executeStep())
    {
        details += plan.getColumn(3).getString() + "\n";
    }
    EXPECT_NE(details.find("idx_tatoeba_jpnexamples_exact"), std::string::npos) << details;
    EXPECT_NE(details.find("idx_tatoeba_jpnenglinks_jpnid_numeric"), std::string::npos) << details;
}

namespace
{
std::vector<uint32_t> scanWrittenForms(SQLite::Database &db, const std::string &pattern, bool onlyGood)
{
    SQLite::Statement query(db, "SELECT TatoebaID FROM TatoebaIndices WHERE as_written LIKE ? "
                                "AND good_example IN (?,?) ORDER BY TatoebaID ASC;");
    query.bind(1, pattern);
    query.bind(2, onlyGood ? 1 : 0);
    query.bind(3, 1);
    std::vector<uint32_t> result;
    while (query.executeStep())
    {
        result.push_back(query.getColumn(0).getUInt());
    }
    return result;
}
} // namespace

TEST(CorpusIndexes, TatoebaSubstringUsesCompactLookupAndTracksChanges)
{
    Nihongo::CorpusAccessPoint corpus(":memory:");
    auto db = corpus.getDatabase();
    db->exec("PRAGMA user_version=2;"
             "CREATE TABLE TatoebaIndices(ID INTEGER PRIMARY KEY, TatoebaID INTEGER, "
             "as_written TEXT, good_example INTEGER, plain_form TEXT, reading TEXT);"
             "INSERT INTO TatoebaIndices(ID,TatoebaID,as_written,good_example) VALUES "
             "(1,4,'\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\x9f',0),(2,2,'\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\x9f',1),(3,2,'"
             "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\x9f',1),"
             "(4,8,'AbC_50%',1),(5,7,NULL,1),(6,9,'',0),(7,12,'\xe8\xa9\xb1\xe3\x81\x97',2);");
    db->exec("CREATE TABLE TatoebaJPNExamples(ID INTEGER,example TEXT);"
             "CREATE TABLE TatoebaENGExamples(ID INTEGER,example TEXT);"
             "CREATE TABLE TatoebaJPNENGLinks(JPNID INTEGER,ENGID INTEGER);");
    const std::vector<std::string> patterns = {"%\xe9\xa3\x9f%",
                                               "%\xe9\xa3\x9f\xe3\x81\xb9%",
                                               "%\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\x9f%",
                                               "%\xe8\xa9\xb1%",
                                               "%abc%",
                                               "%50%%",
                                               "%_%",
                                               "%%",
                                               "%absent%",
                                               "%\xe9\xa3\x9f_\xe3\x81\x9f%"};
    auto parity = [&]()
    {
        for (const auto &pattern : patterns)
        {
            for (const bool good : {false, true})
            {
                EXPECT_EQ(Nihongo::TatoebaSubstring::writtenFormIds(*db, pattern, good),
                          scanWrittenForms(*db, pattern, good))
                    << pattern;
            }
        }
    };
    parity(); // Legacy schema without derived data.
    corpus.ensureIndexes();
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM TatoebaWrittenForms;").getInt(), 4);
    parity();
    // Public consumer exercises InflectionStrategy, not a test-only SQL path.
    Search::DictSearch::TATOEBA consumer(&corpus);
    const std::string word = "\xe9\xa3\x9f\xe3\x81\xb9";
    EXPECT_EQ(consumer.search(std::make_unique<Search::SearchRequest>(word)), (std::vector<uint32_t>{2, 4}));
    auto goodOnly = std::make_unique<Search::SearchRequest>(word);
    goodOnly->enableSearchOnlyGoodExamples();
    EXPECT_EQ(consumer.search(std::move(goodOnly)), (std::vector<uint32_t>{2}));
    SQLite::Statement plan(
        *db, "EXPLAIN QUERY PLAN SELECT TatoebaID FROM TatoebaIndices INDEXED BY idx_tatoeba_indices_as_written WHERE "
             "as_written IN (SELECT value FROM TatoebaWrittenForms WHERE value LIKE '%\xe9\xa3\x9f\xe3\x81\xb9%') "
             "AND good_example IN (0,1) ORDER BY TatoebaID;");
    std::string details;
    while (plan.executeStep())
    {
        details += plan.getColumn(3).getString();
    }
    EXPECT_NE(details.find("idx_tatoeba_indices_as_written"), std::string::npos) << details;
    plan.reset();
    db->exec("INSERT OR ABORT INTO TatoebaIndices(ID,TatoebaID,as_written,good_example) VALUES "
             "(8,1,'\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\x9f',1);"
             "INSERT INTO TatoebaIndices(ID,TatoebaID,as_written,good_example) VALUES "
             "(9,3,'\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\xbe\xe3\x81\x99',1);"
             "UPDATE TatoebaIndices SET as_written='\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\xaa\xe3\x81\x84',good_example=0 "
             "WHERE ID=2;"
             "DELETE FROM TatoebaIndices WHERE ID=1;");
    parity();
    EXPECT_EQ(
        Nihongo::TatoebaSubstring::writtenFormIds(*db, "%\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\xaa\xe3\x81\x84%", false),
        (std::vector<uint32_t>{2}));
    corpus.ensureIndexes(); // Reopen must preserve a maintained catalogue.
    parity();
    db->exec("DROP TABLE TatoebaIndices;"
             "CREATE TABLE TatoebaIndices(ID INTEGER PRIMARY KEY, TatoebaID INTEGER, "
             "as_written TEXT, good_example INTEGER, plain_form TEXT, reading TEXT);"
             "INSERT INTO TatoebaIndices(ID,TatoebaID,as_written,good_example) VALUES "
             "(1,33,'\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x88\xe3\x81\x86',1);");
    // A stale catalogue survives a replaced table; missing triggers force fallback.
    EXPECT_EQ(
        Nihongo::TatoebaSubstring::writtenFormIds(*db, "%\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x88\xe3\x81\x86%", false),
        (std::vector<uint32_t>{33}));
    corpus.ensureIndexes();
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM TatoebaWrittenForms;").getInt(), 1);
    parity();
    db->exec("DROP TRIGGER tatoeba_written_forms_update;");
    corpus.ensureIndexes(); // A partial migration is repaired too.
    parity();
    db->exec("DROP INDEX idx_tatoeba_indices_as_written;");
    EXPECT_EQ(
        Nihongo::TatoebaSubstring::writtenFormIds(*db, "%\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x88\xe3\x81\x86%", false),
        (std::vector<uint32_t>{33}));
    corpus.ensureIndexes();
    parity();
    db->exec("DROP TABLE TatoebaWrittenForms; DROP TRIGGER tatoeba_written_forms_insert; DROP TRIGGER "
             "tatoeba_written_forms_update; PRAGMA user_version=1000;");
    corpus.ensureIndexes(); // Curated schema remains untouched and usable.
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_master WHERE name='TatoebaWrittenForms';").getInt(), 0);
    parity();
}

TEST(CorpusIndexes, TatoebaSubstringRealCorpusParityAndTiming)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Tatoeba);
    Nihongo::CorpusAccessPoint corpus;
    corpus.ensureIndexes();
    auto db = corpus.getDatabase();
    const std::vector<std::string> patterns = {"%\xe6\x97\xa5%",
                                               "%\xe6\x97\xa5\xe6\x9c\xac%",
                                               "%\xe9\xa3\x9f\xe3\x81\xb9%",
                                               "%\xe3\x81\x97\xe3\x81\xa6\xe3\x81\x84\xe3\x82\x8b%",
                                               "%a%",
                                               "%\xe3\x81\x9f%",
                                               "%\xe3\x81\x84%",
                                               "%\xe9\xa3\x9f%\xe3\x81\xb9%",
                                               "%z-no-match%"};
    for (const auto &pattern : patterns)
    {
        for (const bool good : {false, true})
        {
            ASSERT_EQ(Nihongo::TatoebaSubstring::writtenFormIds(*db, pattern, good),
                      scanWrittenForms(*db, pattern, good))
                << pattern;
        }
        std::vector<double> before, after;
        for (int round = 0; round < 7; ++round)
        {
            for (int position = 0; position < 2; ++position)
            {
                const bool accelerated = (position + round) % 2 == 1;
                const auto start = std::chrono::steady_clock::now();
                const auto rows = accelerated ? Nihongo::TatoebaSubstring::writtenFormIds(*db, pattern, false)
                                              : scanWrittenForms(*db, pattern, false);
                const auto elapsed =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                (accelerated ? after : before).push_back(elapsed);
            }
        }
        std::sort(before.begin(), before.end());
        std::sort(after.begin(), after.end());
        std::cout << "[TATOEBA] " << pattern << " scan p50=" << before[3] << " p95=" << before[6]
                  << " ms; lookup p50=" << after[3] << " p95=" << after[6] << " ms\n";
    }
}

TEST(CorpusIndexes, TatoebaSubstringRebuildsAfterImport)
{
    const auto file = std::filesystem::temp_directory_path() /
                      ("kaiwa_tatoeba_substring_" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".db3");
    struct RemoveFile
    {
        std::filesystem::path path;
        ~RemoveFile()
        {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
    } cleanup{file};
    {
        SQLite::Database imported(file.string(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        imported.exec("CREATE TABLE TatoebaIndices(ID INTEGER,TatoebaID INTEGER,as_written TEXT,good_example "
                      "INTEGER,plain_form TEXT,reading TEXT);"
                      "INSERT INTO TatoebaIndices VALUES(1,55,'new',1,NULL,NULL);"
                      "CREATE TABLE TatoebaWrittenForms(value TEXT);"
                      "INSERT INTO TatoebaWrittenForms VALUES('external-derived-data');"
                      "PRAGMA user_version=2;"
                      "CREATE TABLE TatoebaJPNExamples(ID INTEGER,example TEXT);"
                      "CREATE TABLE TatoebaENGExamples(ID INTEGER,example TEXT);"
                      "CREATE TABLE TatoebaJPNENGLinks(ID INTEGER,JPNID TEXT,ENGID TEXT);"
                      "INSERT INTO TatoebaJPNExamples VALUES(55,'new sentence');"
                      "INSERT INTO TatoebaENGExamples VALUES(65,'new translation');"
                      "INSERT INTO TatoebaJPNENGLinks VALUES(1,'55','65');");
    }
    {
        Nihongo::CorpusAccessPoint imported(file.string());
        imported.ensureIndexes();
        ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*imported.getDatabase(), true));
    }
    Nihongo::CorpusAccessPoint target(":memory:");
    auto db = target.getDatabase();
    db->exec("PRAGMA user_version=2;"
             "CREATE TABLE TatoebaIndices(ID INTEGER,TatoebaID INTEGER,as_written TEXT,good_example INTEGER,plain_form "
             "TEXT,reading TEXT);"
             "INSERT INTO TatoebaIndices VALUES(1,44,'old',1,NULL,NULL);");
    db->exec("CREATE TABLE TatoebaJPNExamples(ID INTEGER,example TEXT);"
             "CREATE TABLE TatoebaENGExamples(ID INTEGER,example TEXT);"
             "CREATE TABLE TatoebaJPNENGLinks(ID INTEGER,JPNID TEXT,ENGID TEXT);"
             "INSERT INTO TatoebaJPNExamples VALUES(44,'old sentence');"
             "INSERT INTO TatoebaENGExamples VALUES(64,'old translation');"
             "INSERT INTO TatoebaJPNENGLinks VALUES(1,'44','64');");
    target.ensureIndexes();
    ASSERT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    ASSERT_TRUE(target.mergeDatabase(file.string()));
    EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
    Search::DictSearch::TATOEBA consumer(&target);
    EXPECT_EQ(consumer.translated_examples_exactly("new sentence"), (std::vector<uint32_t>{55}));
    EXPECT_EQ(consumer.examples_by_english_text("new"), (std::vector<uint32_t>{55}));
    EXPECT_EQ(db->execAndGet("SELECT value FROM TatoebaWrittenForms;").getString(), "old");
    EXPECT_EQ(Nihongo::TatoebaSubstring::writtenFormIds(*db, "%new%", false), (std::vector<uint32_t>{55}));
    target.ensureIndexes();
    EXPECT_EQ(db->execAndGet("SELECT value FROM TatoebaWrittenForms;").getString(), "new");
    EXPECT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    EXPECT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
    EXPECT_EQ(consumer.translated_examples_exactly("new sentence"), (std::vector<uint32_t>{55}));
    EXPECT_EQ(consumer.examples_by_english_text("new"), (std::vector<uint32_t>{55}));
    EXPECT_EQ(Nihongo::TatoebaSubstring::writtenFormIds(*db, "%new%", false), (std::vector<uint32_t>{55}));
}

namespace
{
std::vector<uint32_t> sentenceRows(SQLite::Database &db, const std::string &sql, const std::string &pattern)
{
    SQLite::Statement query(db, sql);
    query.bind(1, pattern);
    std::vector<uint32_t> rows;
    while (query.executeStep())
    {
        rows.push_back(query.getColumn(0).getUInt());
    }
    return rows;
}

std::string sentenceSQL(SQLite::Database &db, bool english, const std::string &pattern, bool indexed)
{
    const std::string candidates =
        indexed ? Nihongo::TatoebaSubstring::sentenceConstraint(db, english, pattern,
                                                                english ? "TatoebaENGExamples.rowid" : "rowid", 1)
                : "";
    if (english)
    {
        return "SELECT DISTINCT JPNID FROM TatoebaENGExamples " +
               std::string(candidates.empty() ? "" : "NOT INDEXED ") +
               "JOIN TatoebaJPNENGLinks ON TatoebaENGExamples.ID=ENGID WHERE example LIKE ?1 COLLATE NOCASE " +
               candidates + (candidates.empty() ? "" : " AND CAST(ENGID AS NUMERIC)=TatoebaENGExamples.ID ") +
               "ORDER BY JPNID ASC";
    }
    return "SELECT ID FROM TatoebaJPNExamples WHERE example LIKE ?1 " + candidates + "ORDER BY ID";
}
} // namespace

TEST(CorpusIndexes, TatoebaSentenceSubstringsPreserveConsumersAndLifecycle)
{
    Nihongo::CorpusAccessPoint corpus(":memory:");
    auto db = corpus.getDatabase();
    db->exec("PRAGMA user_version=2;"
             "CREATE TABLE TatoebaJPNExamples(ID INTEGER,example TEXT);"
             "CREATE TABLE TatoebaENGExamples(ID INTEGER,example TEXT);"
             "CREATE TABLE TatoebaJPNENGLinks(ID INTEGER,JPNID TEXT,ENGID TEXT);"
             "CREATE TABLE TatoebaIndices(ID INTEGER,TatoebaID INTEGER,as_written TEXT,good_example INTEGER,"
             "plain_form TEXT,reading TEXT);"
             "CREATE TABLE TatoebaAudio(ID INTEGER,AudioID INTEGER);"
             "INSERT INTO TatoebaJPNExamples VALUES(1,'abc beyond words'),(2,'AbC_50%'),(3,'abc unlinked'),"
             "(4,NULL),(5,''),(6,'xyz');"
             "INSERT INTO TatoebaENGExamples VALUES(10,'abc computer'),(20,'AbC_50%'),(30,'abc unlinked'),"
             "(40,NULL),(50,''),(60,'xyz');"
             "INSERT INTO TatoebaJPNENGLinks VALUES(1,'1','10'),(2,'2','20'),(3,'1','20'),(4,'1','10'),"
             "(5,'6','060'),(6,'2','20.0'),(7,'2','20x');"
             "INSERT INTO TatoebaIndices VALUES(1,6,'abc',1,NULL,NULL);"
             "INSERT INTO TatoebaAudio VALUES(1,101),(6,106);");
    Search::DictSearch::TATOEBA consumer(&corpus);
    const std::vector<std::string> patterns = {"%abc%",
                                               "%ab%",
                                               "%a%",
                                               "%%",
                                               "%_%",
                                               "%50%%",
                                               "%bC_%",
                                               "%z-no-match%",
                                               "abc%",
                                               "%xyz%",
                                               "%AbC%",
                                               std::string("%abc\0z%", 7),
                                               std::string("%\xff%", 3)};
    auto parity = [&]()
    {
        for (bool english : {false, true})
        {
            for (const auto &pattern : patterns)
            {
                EXPECT_EQ(sentenceRows(*db, sentenceSQL(*db, english, pattern, false), pattern),
                          sentenceRows(*db, sentenceSQL(*db, english, pattern, true), pattern))
                    << pattern;
            }
        }
    };
    parity();
    corpus.ensureIndexes();
    ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
    EXPECT_TRUE(Nihongo::TatoebaSubstring::sentenceConstraint(*db, false, "%ab%", "rowid", 1).empty());
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceConstraint(*db, false, "%abc%", "rowid", 1).empty());
    parity();
    EXPECT_EQ(consumer.examples_for_inflected_form("abc"), (std::vector<uint32_t>{1, 2, 3, 6}));
    EXPECT_EQ(consumer.voiced_examples_for_inflected_form("abc"), (std::vector<uint32_t>{1, 6}));
    EXPECT_EQ(consumer.examples_by_english_text("abc"), (std::vector<uint32_t>{1, 2}));
    EXPECT_EQ(consumer.examples_by_english_text("abc", 1), (std::vector<uint32_t>{1}));
    EXPECT_EQ(consumer.examples_by_english_text("xyz"), (std::vector<uint32_t>{6}));
    auto random = consumer.examples_containing("abc", 99);
    std::sort(random.begin(), random.end());
    EXPECT_EQ(random, (std::vector<uint32_t>{1, 2}));
    EXPECT_EQ(consumer.examples_containing("abc", 1).size(), 1U);
    EXPECT_TRUE(consumer.examples_containing("", 1).empty());
    EXPECT_TRUE(consumer.examples_containing("abc", 0).empty());
    EXPECT_TRUE(consumer.examples_by_english_text("").empty());
    EXPECT_EQ(consumer.search(std::make_unique<Search::SearchRequest>("abc")), (std::vector<uint32_t>{1, 2, 6}));
    // Rollback must restore readiness along with the source data.
    db->exec("BEGIN; UPDATE TatoebaJPNExamples SET example='replacement';");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    db->exec("ROLLBACK;");
    EXPECT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    // INSERT, UPDATE, DELETE and REPLACE invalidate optional indexes. The scan
    // sees the changes immediately; the next open/heal restores acceleration.
    for (const auto &sql :
         {"INSERT INTO TatoebaJPNExamples VALUES(7,'abc new');",
          "UPDATE TatoebaJPNExamples SET example='changed abc' WHERE ID=1;",
          "DELETE FROM TatoebaJPNExamples WHERE ID=7;",
          "INSERT OR REPLACE INTO TatoebaJPNExamples(rowid,ID,example) VALUES(1,1,'abc replaced');",
          "INSERT INTO TatoebaENGExamples VALUES(70,'abc new');",
          "UPDATE TatoebaENGExamples SET example='changed abc' WHERE ID=10;",
          "DELETE FROM TatoebaENGExamples WHERE ID=70;",
          "INSERT OR REPLACE INTO TatoebaENGExamples(rowid,ID,example) VALUES(1,10,'abc replaced');",
          "INSERT INTO TatoebaJPNENGLinks VALUES(8,'3','30');", "UPDATE TatoebaJPNENGLinks SET ENGID='60' WHERE ID=8;",
          "DELETE FROM TatoebaJPNENGLinks WHERE ID=8;"})
    {
        db->exec(sql);
        EXPECT_TRUE(!Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false) ||
                    !Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
        parity();
        corpus.ensureIndexes();
        ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
        ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
        parity();
    }
    db->exec("DROP TRIGGER TatoebaENGSubstrings_links_insert;");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
    parity();
    corpus.ensureIndexes();
    ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
    db->exec("INSERT INTO TatoebaENGExamples VALUES('bad-id','abc malformed');"
             "INSERT INTO TatoebaJPNENGLinks VALUES(9,'4','bad-id');");
    corpus.ensureIndexes();
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
    EXPECT_EQ(consumer.examples_by_english_text("abc"), (std::vector<uint32_t>{1, 2, 4}));
    parity();
    db->exec("DELETE FROM TatoebaENGExamples WHERE ID='bad-id'; DELETE FROM TatoebaJPNENGLinks WHERE ID=9;");
    corpus.ensureIndexes();
    EXPECT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
    db->exec("DROP TABLE TatoebaJPNExamples; CREATE TABLE TatoebaJPNExamples(ID INTEGER,example TEXT);"
             "INSERT INTO TatoebaJPNExamples VALUES(8,'abc imported');");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    parity();
    corpus.ensureIndexes();
    EXPECT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    parity();
    db->exec("DROP TABLE TatoebaJPNSubstrings; PRAGMA user_version=1000;");
    corpus.ensureIndexes();
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    parity();
    corpus.dropAll();
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_master WHERE type IN ('table','view','trigger') "
                             "AND name NOT LIKE 'sqlite_%';")
                  .getInt(),
              0);
}

TEST(CorpusIndexes, TatoebaSentenceSubstringRealCorpusParityAndTiming)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Tatoeba);
    Nihongo::CorpusAccessPoint corpus;
    corpus.ensureIndexes();
    auto db = corpus.getDatabase();
    Search::DictSearch::TATOEBA consumer(&corpus);
    ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, true));
    for (bool english : {false, true})
    {
        const std::vector<std::string> patterns =
            english ? std::vector<std::string>{"%computer%", "%Thank you%", "%the%", "%a%", "%z-no-match%"}
                    : std::vector<std::string>{"%\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\x9f%",
                                               "%\xe3\x81\x97\xe3\x81\xa6\xe3\x81\x84\xe3\x82\x8b%",
                                               "%\xe6\x97\xa5\xe6\x9c\xac%", "%\xe3\x81\x84%", "%z-no-match%"};
        for (const auto &pattern : patterns)
        {
            const auto scan = sentenceSQL(*db, english, pattern, false);
            const auto indexed = sentenceSQL(*db, english, pattern, true);
            const auto expected = sentenceRows(*db, scan, pattern);
            ASSERT_EQ(expected, sentenceRows(*db, indexed, pattern)) << pattern;
            std::vector<double> before, after;
            for (int round = 0; round < 7; ++round)
            {
                for (int position = 0; position < 2; ++position)
                {
                    const bool fast = (round + position) % 2 == 1;
                    const auto start = std::chrono::steady_clock::now();
                    const auto rows = sentenceRows(*db, fast ? indexed : scan, pattern);
                    ASSERT_EQ(expected, rows);
                    (fast ? after : before)
                        .push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                                       .count());
                }
            }
            std::sort(before.begin(), before.end());
            std::sort(after.begin(), after.end());
            std::cout << "[SENTENCE] " << (english ? "ENG " : "JPN ") << pattern << " rows=" << expected.size()
                      << " scan p50=" << before[3] << " p95=" << before[6] << " ms; lookup p50=" << after[3]
                      << " p95=" << after[6] << " ms\n";
            const std::string term = pattern.substr(1, pattern.size() - 2);
            if (english)
            {
                EXPECT_EQ(consumer.examples_by_english_text(term), expected);
                auto limited = expected;
                if (limited.size() > 3)
                {
                    limited.resize(3);
                }
                EXPECT_EQ(consumer.examples_by_english_text(term, 3), limited);
            }
            else
            {
                const auto linked = sentenceRows(*db,
                                                 "SELECT ID FROM TatoebaJPNExamples WHERE example LIKE ? "
                                                 "AND ID IN (SELECT JPNID FROM TatoebaJPNENGLinks) ORDER BY ID;",
                                                 pattern);
                auto random = consumer.examples_containing(term, linked.size() + 1);
                std::sort(random.begin(), random.end());
                EXPECT_EQ(random, linked);
                auto unionRows =
                    sentenceRows(*db,
                                 "SELECT TatoebaID FROM TatoebaIndices WHERE as_written=substr(?1,2,length(?1)-2) "
                                 "UNION SELECT ID FROM TatoebaJPNExamples WHERE example LIKE ?1;",
                                 pattern);
                EXPECT_EQ(consumer.examples_for_inflected_form(term), unionRows);
            }
        }
    }
    std::cout << "[SENTENCE] FTS data payload bytes="
              << db->execAndGet("SELECT (SELECT sum(length(block)) FROM TatoebaJPNSubstrings_data) + "
                                "(SELECT sum(length(block)) FROM TatoebaENGSubstrings_data);")
                     .getInt64()
              << "\n";
}
