#include <gtest/gtest.h>

#include "dicts/corpus_base.hh"
#include "dicts/tatoeba_substring.hh"
#include "settings/manager.hh"
#include "../dict_requirements.hh"

#include <SQLiteCpp/SQLiteCpp.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace
{
struct ImportFile
{
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("kaiwa_import_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".db3");
    ~ImportFile()
    {
        for (const auto &suffix : {"", "-wal", "-shm", "-journal"})
        {
            std::error_code ignored;
            std::filesystem::remove(path.string() + suffix, ignored);
        }
    }
};
std::string schema(SQLite::Database &db)
{
    return db
        .execAndGet("SELECT group_concat(sql,'|') FROM "
                    "(SELECT sql FROM sqlite_master WHERE sql IS NOT NULL ORDER BY name);")
        .getString();
}
} // namespace

TEST(CorpusImport, PreservesSourceSchemaAndLegacyRows)
{
    ImportFile file;
    {
        SQLite::Database source(file.path.string(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        source.exec(R"SQL(
CREATE TABLE Records(ID INTEGER PRIMARY KEY AUTOINCREMENT,
    word TEXT NOT NULL COLLATE NOCASE UNIQUE ON CONFLICT IGNORE,
    amount INTEGER CHECK(amount>0), status TEXT DEFAULT 'pending',
    doubled INTEGER GENERATED ALWAYS AS (amount*2) STORED,
    label TEXT GENERATED ALWAYS AS (word||status) VIRTUAL);
INSERT INTO Records(ID,word,amount) VALUES(2,'Alpha',3),(99,'deleted',1);
DELETE FROM Records WHERE ID=99;
CREATE TABLE EmptySequence(ID INTEGER PRIMARY KEY AUTOINCREMENT);
INSERT INTO EmptySequence VALUES(44);
DELETE FROM EmptySequence;
CREATE TABLE Composite(a TEXT,b INTEGER,PRIMARY KEY(a,b)) WITHOUT ROWID, STRICT;
INSERT INTO Composite VALUES('key',7);
CREATE TABLE Child(ID INTEGER PRIMARY KEY,parent INTEGER REFERENCES Records(ID));
INSERT INTO Child VALUES(8,2);
CREATE TABLE Legacy(ID INT,value BLOB);
INSERT INTO Legacy VALUES(1,x'00ff'),(1,x'00ff'),('bad',NULL),(NULL,42);
CREATE TABLE "odd"";DROP TABLE untouched;--"("col""name" TEXT DEFAULT 'x;y');
INSERT INTO "odd"";DROP TABLE untouched;--" VALUES('quoted');
)SQL");
    }
    Nihongo::CorpusAccessPoint target(":memory:");
    auto db = target.getDatabase();
    db->exec("CREATE TABLE untouched(value TEXT); INSERT INTO untouched VALUES('keep');"
             "CREATE TABLE Records(ID INT,word TEXT); INSERT INTO Records VALUES(50,'old');");
    ASSERT_TRUE(target.mergeDatabase(file.path.string()));
    EXPECT_EQ(db->execAndGet("SELECT pk FROM pragma_table_info('Records') WHERE name='ID';").getInt(), 1);
    EXPECT_EQ(db->execAndGet("SELECT doubled FROM Records WHERE ID=2;").getInt(), 6);
    EXPECT_EQ(db->execAndGet("SELECT label FROM Records WHERE ID=2;").getString(), "Alphapending");
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM Records WHERE word='alpha';").getInt(), 1);
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM pragma_table_xinfo('Records') WHERE hidden IN (2,3);").getInt(), 2);
    EXPECT_THROW(db->exec("INSERT OR ABORT INTO Records(word,amount) VALUES('ALPHA',1);"), SQLite::Exception);
    EXPECT_THROW(db->exec("INSERT INTO Records(word,amount) VALUES('negative',-1);"), SQLite::Exception);
    EXPECT_THROW(db->exec("INSERT INTO Records(word,amount) VALUES(NULL,1);"), SQLite::Exception);
    db->exec("INSERT INTO Records(word,amount) VALUES('new',4); INSERT INTO EmptySequence DEFAULT VALUES;");
    EXPECT_EQ(db->execAndGet("SELECT ID FROM Records WHERE word='new';").getInt(), 100);
    EXPECT_EQ(db->execAndGet("SELECT ID FROM EmptySequence;").getInt(), 45);
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM Composite WHERE a='key' AND b=7;").getInt(), 1);
    EXPECT_THROW(db->exec("INSERT INTO Composite VALUES('key',7);"), SQLite::Exception);
    EXPECT_THROW(db->exec("INSERT INTO Composite VALUES('other','text');"), SQLite::Exception);
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM pragma_foreign_key_list('Child');").getInt(), 1);
    EXPECT_EQ(db->execAndGet("SELECT parent FROM Child WHERE ID=8;").getInt(), 2);
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM Legacy;").getInt(), 4);
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM Legacy WHERE ID=1 AND typeof(value)='blob';").getInt(), 2);
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM Legacy WHERE typeof(ID)='text' OR ID IS NULL;").getInt(), 2);
    EXPECT_EQ(db->execAndGet("SELECT pk FROM pragma_table_info('Legacy') WHERE name='ID';").getInt(), 0);
    EXPECT_EQ(db->execAndGet("SELECT \"col\"\"name\" FROM \"odd\"\";DROP TABLE untouched;--\";").getString(), "quoted");
    EXPECT_EQ(db->execAndGet("SELECT value FROM untouched;").getString(), "keep");
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM pragma_database_list WHERE name='external';").getInt(), 0);
}

TEST(CorpusImport, RollsBackEveryTableAndDerivedReadinessOnFailure)
{
    ImportFile file;
    {
        SQLite::Database source(file.path.string(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        source.exec("CREATE TABLE TatoebaJPNExamples(ID INTEGER PRIMARY KEY,example TEXT);"
                    "INSERT INTO TatoebaJPNExamples VALUES(9,'new sentence');"
                    "CREATE TABLE First(ID INTEGER PRIMARY KEY AUTOINCREMENT,value TEXT);"
                    "INSERT INTO First VALUES(1,'new');"
                    "CREATE TABLE Invalid(ID INTEGER PRIMARY KEY,value INTEGER CHECK(value>0));"
                    "PRAGMA ignore_check_constraints=ON; INSERT INTO Invalid VALUES(1,-1);");
    }
    Nihongo::CorpusAccessPoint target(":memory:");
    auto db = target.getDatabase();
    db->exec("PRAGMA user_version=2;"
             "CREATE TABLE TatoebaJPNExamples(ID INTEGER,example TEXT);"
             "INSERT INTO TatoebaJPNExamples VALUES(1,'old sentence');"
             "CREATE TABLE TatoebaJPNENGLinks(JPNID TEXT,ENGID TEXT);"
             "INSERT INTO TatoebaJPNENGLinks VALUES('1','2');"
             "CREATE TABLE First(ID INTEGER PRIMARY KEY AUTOINCREMENT,value TEXT);"
             "INSERT INTO First VALUES(700,'old');"
             "CREATE INDEX original_index ON First(value);"
             "CREATE TRIGGER original_trigger AFTER UPDATE ON First BEGIN SELECT 1; END;"
             "CREATE TABLE Invalid(ID INTEGER,value INTEGER); INSERT INTO Invalid VALUES(2,99);");
    target.ensureIndexes();
    ASSERT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    ASSERT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    const auto before = schema(*db);
    EXPECT_FALSE(target.mergeDatabase(file.path.string()));
    EXPECT_EQ(schema(*db), before);
    EXPECT_EQ(db->execAndGet("SELECT example FROM TatoebaJPNExamples;").getString(), "old sentence");
    EXPECT_EQ(db->execAndGet("SELECT value FROM First;").getString(), "old");
    EXPECT_EQ(db->execAndGet("SELECT seq FROM sqlite_sequence WHERE name='First';").getInt(), 700);
    EXPECT_EQ(db->execAndGet("SELECT value FROM Invalid;").getInt(), 99);
    EXPECT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    EXPECT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM pragma_database_list WHERE name='external';").getInt(), 0);
    // A fixed source can be retried on the same connection after rollback.
    {
        SQLite::Database source(file.path.string(), SQLite::OPEN_READWRITE);
        source.exec("UPDATE Invalid SET value=1;");
    }
    ASSERT_TRUE(target.mergeDatabase(file.path.string()));
    EXPECT_EQ(db->execAndGet("SELECT value FROM First;").getString(), "new");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    EXPECT_FALSE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
    target.ensureIndexes();
    EXPECT_TRUE(Nihongo::TatoebaSubstring::exactSentenceIndexReady(*db));
    EXPECT_TRUE(Nihongo::TatoebaSubstring::sentenceIndexReady(*db, false));
}

TEST(CorpusImport, RejectsUnsupportedSourcesAndKeepsUnownedAttachments)
{
    ImportFile file;
    {
        SQLite::Database source(file.path.string(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        source.exec("CREATE TABLE First(ID INTEGER PRIMARY KEY); INSERT INTO First VALUES(1);"
                    "CREATE VIRTUAL TABLE CustomVirtual USING fts5(value);");
    }
    Nihongo::CorpusAccessPoint target(":memory:");
    auto db = target.getDatabase();
    db->exec("CREATE TABLE First(ID INT); INSERT INTO First VALUES(2);");
    const auto before = schema(*db);
    EXPECT_FALSE(target.mergeDatabase(file.path.string()));
    EXPECT_EQ(schema(*db), before);
    EXPECT_EQ(db->execAndGet("SELECT ID FROM First;").getInt(), 2);
    ImportFile missing;
    EXPECT_FALSE(target.mergeDatabase(missing.path.string()));
    EXPECT_FALSE(std::filesystem::exists(missing.path));
    db->exec("ATTACH DATABASE ':memory:' AS external;");
    EXPECT_FALSE(target.mergeDatabase(file.path.string()));
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM pragma_database_list WHERE name='external';").getInt(), 1);
    db->exec("DETACH DATABASE external;");
}

TEST(CorpusImport, RetiresOnlyOwnedIndexesForVerifiedRowidKeys)
{
    const std::vector<std::pair<std::string, std::string>> indexes = {
        {"TatoebaJPNExamples", "idx_tatoeba_jpnexamples_id"},
        {"TatoebaENGExamples", "idx_tatoeba_engexamples_id"},
        {"UniDic", "idx_unidic_id"},
        {"JLPT", "idx_jlpt_id"}};
    for (const auto &[table, index] : indexes)
    {
        for (const std::string definition :
             {"ID INTEGER PRIMARY KEY,example TEXT)", "ID INT,example TEXT)",
              "ID INTEGER PRIMARY KEY DESC,example TEXT)", "ID INTEGER,example TEXT,PRIMARY KEY(ID,example))",
              "ID INTEGER PRIMARY KEY,example TEXT) WITHOUT ROWID"})
        {
            SCOPED_TRACE(table + ": " + definition);
            const bool native = definition == "ID INTEGER PRIMARY KEY,example TEXT)";
            Nihongo::CorpusAccessPoint corpus(":memory:");
            auto db = corpus.getDatabase();
            db->exec("PRAGMA user_version=2; CREATE TABLE " + table + "(" + definition + "; INSERT INTO " + table +
                     " VALUES(1,'test');");
            const auto exists = [&]()
            {
                SQLite::Statement query(*db, "SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND name=?;");
                query.bind(1, index);
                return query.executeStep() && query.getColumn(0).getInt() != 0;
            };
            corpus.ensureIndexes();
            EXPECT_EQ(exists(), !native);
            if (native)
            {
                db->exec("CREATE INDEX " + index + " ON " + table + "(ID);");
                corpus.ensureIndexes();
                EXPECT_FALSE(exists());
                // Same private name with a different definition is retained.
                for (const auto &ddl : {"CREATE INDEX " + index + " ON " + table + "(ID,example);",
                                        "CREATE UNIQUE INDEX " + index + " ON " + table + "(ID);",
                                        "CREATE INDEX " + index + " ON " + table + "(ID) WHERE ID>0;",
                                        "CREATE INDEX " + index + " ON " + table + "(ID COLLATE NOCASE);"})
                {
                    db->exec(ddl);
                    const auto before = schema(*db);
                    corpus.ensureIndexes();
                    EXPECT_EQ(schema(*db), before);
                    db->exec("DROP INDEX " + index + ";");
                }
                db->exec("CREATE INDEX " + index + " ON " + table + "(ID); PRAGMA user_version=1002;");
                const auto before = schema(*db);
                corpus.ensureIndexes();
                EXPECT_EQ(schema(*db), before);
            }
        }
    }
}

TEST(CorpusImport, RealSentenceDataParityAndImportCost)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Tatoeba);
    ImportFile sourceFile, targetFile, baselineFile;
    {
        SQLite::Database source(sourceFile.path.string(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        SQLite::Statement attach(source, "ATTACH DATABASE ? AS corpus;");
        attach.bind(1, Settings::getMainDatabasePath());
        attach.exec();
        // Validate before imposing a key on this measured source fixture.
        ASSERT_EQ(source
                      .execAndGet("SELECT COUNT(*) FROM corpus.TatoebaJPNExamples "
                                  "WHERE ID IS NULL OR typeof(ID)<>'integer';")
                      .getInt(),
                  0);
        ASSERT_EQ(source.execAndGet("SELECT COUNT(*)-COUNT(DISTINCT ID) FROM corpus.TatoebaJPNExamples;").getInt(), 0);
        source.exec("CREATE TABLE TatoebaJPNExamples(ID INTEGER PRIMARY KEY AUTOINCREMENT,example TEXT);"
                    "INSERT INTO TatoebaJPNExamples SELECT ID,example FROM corpus.TatoebaJPNExamples;");
    }
    Nihongo::CorpusAccessPoint target(targetFile.path.string()), baseline(baselineFile.path.string());
    auto db = target.getDatabase();
    auto old = baseline.getDatabase();
    {
        SQLite::Statement attach(*old, "ATTACH DATABASE ? AS source;");
        attach.bind(1, sourceFile.path.string());
        attach.exec();
    }
    std::vector<double> preserved, ctas;
    for (int round = 0; round < 5; ++round)
    {
        for (int position = 0; position < 2; ++position)
        {
            const bool preserve = (round + position) % 2 == 0;
            const auto started = std::chrono::steady_clock::now();
            if (preserve)
            {
                ASSERT_TRUE(target.mergeDatabase(sourceFile.path.string()));
            }
            else
            {
                // Today's by-ID index is included so this is a useful baseline,
                // rather than a comparison with an unindexed CTAS table.
                old->exec("DROP TABLE IF EXISTS main.TatoebaJPNExamples;"
                          "CREATE TABLE TatoebaJPNExamples AS SELECT * FROM source.TatoebaJPNExamples;"
                          "CREATE INDEX idx_tatoeba_jpnexamples_id ON TatoebaJPNExamples(ID);");
            }
            const auto elapsed =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            (preserve ? preserved : ctas).push_back(elapsed);
            std::cout << "[IMPORT] round=" << round << " preserved=" << preserve << " ms=" << elapsed << "\n";
        }
    }
    {
        SQLite::Statement attach(*db, "ATTACH DATABASE ? AS source;");
        attach.bind(1, sourceFile.path.string());
        attach.exec();
    }
    ASSERT_EQ(db->execAndGet("SELECT COUNT(*) FROM (SELECT ID,example,typeof(ID),typeof(example) "
                             "FROM main.TatoebaJPNExamples EXCEPT SELECT ID,example,typeof(ID),typeof(example) "
                             "FROM source.TatoebaJPNExamples);")
                  .getInt(),
              0);
    ASSERT_EQ(db->execAndGet("SELECT COUNT(*) FROM (SELECT ID,example,typeof(ID),typeof(example) "
                             "FROM source.TatoebaJPNExamples EXCEPT SELECT ID,example,typeof(ID),typeof(example) "
                             "FROM main.TatoebaJPNExamples);")
                  .getInt(),
              0);
    EXPECT_EQ(
        old->execAndGet(
               "SELECT COUNT(*) FROM (SELECT ID,example,typeof(ID),typeof(example),SUM(delta) AS d FROM "
               "(SELECT ID,example,typeof(ID),typeof(example),1 AS delta FROM main.TatoebaJPNExamples "
               "UNION ALL SELECT ID,example,typeof(ID),typeof(example),-1 AS delta FROM source.TatoebaJPNExamples) "
               "GROUP BY 1,2,3,4 HAVING d<>0);")
            .getInt(),
        0);
    const auto count = db->execAndGet("SELECT COUNT(*) FROM TatoebaJPNExamples;").getInt();
    ASSERT_GT(count, 100000);
    ASSERT_EQ(count, old->execAndGet("SELECT COUNT(*) FROM TatoebaJPNExamples;").getInt());
    SQLite::Statement plan(*db, "EXPLAIN QUERY PLAN SELECT example FROM TatoebaJPNExamples WHERE ID=1;");
    ASSERT_TRUE(plan.executeStep());
    EXPECT_NE(plan.getColumn(3).getString().find("INTEGER PRIMARY KEY"), std::string::npos);
    std::sort(preserved.begin(), preserved.end());
    std::sort(ctas.begin(), ctas.end());
    const auto bytes = db->execAndGet("SELECT (page_count-freelist_count)*page_size "
                                      "FROM pragma_page_count(),pragma_freelist_count(),pragma_page_size();")
                           .getInt64();
    const auto oldBytes = old->execAndGet("SELECT (page_count-freelist_count)*page_size "
                                          "FROM pragma_page_count(),pragma_freelist_count(),pragma_page_size();")
                              .getInt64();
    plan.reset();
    const auto healStart = std::chrono::steady_clock::now();
    target.ensureIndexes();
    const auto healMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - healStart).count();
    baseline.ensureIndexes();
    const auto healedBytes = db->execAndGet("SELECT (page_count-freelist_count)*page_size "
                                            "FROM pragma_page_count(),pragma_freelist_count(),pragma_page_size();")
                                 .getInt64();
    const auto oldHealedBytes = old->execAndGet("SELECT (page_count-freelist_count)*page_size "
                                                "FROM pragma_page_count(),pragma_freelist_count(),pragma_page_size();")
                                    .getInt64();
    EXPECT_EQ(db->execAndGet("PRAGMA integrity_check;").getString(), "ok");
    std::cout << "[IMPORT] SQLite=" << db->execAndGet("SELECT sqlite_version();").getString() << " rows=" << count
              << " preserved p50/max ms=" << preserved[2] << "/" << preserved[4]
              << " CTAS+ID-index p50/max ms=" << ctas[2] << "/" << ctas[4] << " active bytes preserved=" << bytes
              << " CTAS+ID-index=" << oldBytes << "\n";
    std::cout << "[IMPORT] ensureIndexes ms=" << healMs << " healed active bytes preserved=" << healedBytes
              << " CTAS+ID-index=" << oldHealedBytes << "\n";
}
