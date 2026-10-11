#include <gtest/gtest.h>
#include "../dict_requirements.hh"
#include "dicts/corpus_base.hh"
#include "dicts/tatoeba_substring.hh"
#include "dict_search.hh"
#include "dicts/base_dict_compiler.hh"
#include "dicts/dict_mgmt.hh"
#include <filesystem>
#include "metrics/sql_trace.hh"
#include "dicts/query_cache.hh"
#include "kaiwa_snippet.hh"
#include "card_details.hh"
#include <thread>
#include <atomic>
#include "nihongo/tatoeba_search.hh"
#include "nihongo/jmdict_search.hh"
#include "settings/manager.hh"
#include <SQLiteCpp/SQLiteCpp.h>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <vector>

namespace
{
std::vector<uint32_t> originalWords(SQLite::Database &db, const std::string &pattern, bool good, bool reading)
{
    SQLite::Statement query(db, "SELECT TatoebaID FROM TatoebaIndices WHERE " +
                                    std::string(reading ? "reading" : "plain_form") +
                                    " LIKE ? AND good_example IN (?,?) ORDER BY TatoebaID;");
    query.bind(1, pattern);
    query.bind(2, good ? 1 : 0);
    query.bind(3, 1);
    std::vector<uint32_t> result;
    while (query.executeStep())
    {
        result.push_back(query.getColumn(0).getUInt());
    }
    return result;
}
std::vector<uint32_t> consumerWords(Nihongo::CorpusAccessPoint &corpus, const std::string &pattern, bool reading)
{
    Search::SearchRequest request(pattern);
    if (reading)
    {
        return TatoebaSearchStrategies::ReadingStrategy(&corpus).search(request);
    }
    return TatoebaSearchStrategies::KanjiStrategy(&corpus).search(request);
}
} // namespace

TEST(SearchFollowups, WordCataloguesPreserveLikeFlagsDuplicatesAndLifecycle)
{
    Nihongo::CorpusAccessPoint corpus(":memory:");
    auto db = corpus.getDatabase();
    db->exec("PRAGMA user_version=2; CREATE TABLE TatoebaIndices(ID INTEGER PRIMARY KEY,TatoebaID INTEGER,"
             "reading TEXT,plain_form TEXT,as_written TEXT,good_example INTEGER);"
             "INSERT INTO TatoebaIndices VALUES(1,5,'Abc','Abc','Abc',1),(2,2,'abc','abc','abc',0),"
             "(3,5,'Abc','Abc','Abc',1),(4,7,'a_c%','a_c%','a_c%',1),(5,9,'other','other','other',2),"
             "(6,1,NULL,NULL,NULL,NULL),(7,3,'','',NULL,1);");
    const auto parity = [&]()
    {
        for (bool reading : {true, false})
        {
            for (bool good : {true, false})
            {
                for (const std::string pattern : {"a%", "%bc", "a_c%", "%", "_", "", "other", "none", "new%"})
                {
                    EXPECT_EQ(Nihongo::TatoebaSubstring::wordIds(*db, pattern, good, reading),
                              originalWords(*db, pattern, good, reading));
                    Search::SearchRequest request(pattern);
                    const auto actual = consumerWords(corpus, pattern, reading);
                    auto expected = originalWords(*db, request.getStringToSearch(),
                                                  request.shouldSearchOnlyGoodExamples(), reading);
                    EXPECT_EQ(actual, expected);
                }
            }
        }
    };
    parity();
    corpus.ensureIndexes();
    ASSERT_TRUE(Nihongo::TatoebaSubstring::wordIndexReady(*db, true));
    ASSERT_TRUE(Nihongo::TatoebaSubstring::wordIndexReady(*db, false));
    parity();
    db->exec("INSERT INTO TatoebaIndices VALUES(8,11,'new','new','new',1);"
             "UPDATE TatoebaIndices SET reading='newer',plain_form='newer',good_example=1 WHERE ID=2;"
             "DELETE FROM TatoebaIndices WHERE ID=1;"
             "INSERT OR REPLACE INTO TatoebaIndices VALUES(3,12,'newest','newest','newest',1);");
    parity();
    db->exec("PRAGMA case_sensitive_like=ON;");
    parity();
    db->exec("PRAGMA case_sensitive_like=OFF; BEGIN; UPDATE TatoebaIndices SET reading=x'616263' WHERE ID=8;");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::wordIndexReady(*db, true));
    parity();
    db->exec("ROLLBACK;");
    EXPECT_TRUE(Nihongo::TatoebaSubstring::wordIndexReady(*db, true));
    parity();
    db->exec("DROP INDEX TatoebaReadings_like; DROP TRIGGER TatoebaPlainForms_update;");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::wordIndexReady(*db, true));
    EXPECT_FALSE(Nihongo::TatoebaSubstring::wordIndexReady(*db, false));
    parity();
    corpus.ensureIndexes();
    parity();
    db->exec("ALTER TABLE TatoebaIndices RENAME TO OldIndices;"
             "CREATE TABLE TatoebaIndices(ID INTEGER,TatoebaID INTEGER,reading TEXT,plain_form TEXT,as_written "
             "TEXT,good_example INTEGER);"
             "INSERT INTO TatoebaIndices VALUES(1,22,'new source','new source','new source',1);");
    EXPECT_FALSE(Nihongo::TatoebaSubstring::wordIndexReady(*db, true));
    parity();
    // Renaming source also renames the old index names; normal replacement drops them.
    db->exec("DROP TABLE OldIndices;");
    corpus.ensureIndexes();
    parity();
    db->exec("PRAGMA user_version=1002; DROP TABLE TatoebaReadings;");
    corpus.ensureIndexes();
    EXPECT_FALSE(Nihongo::TatoebaSubstring::wordIndexReady(*db, true));
    parity();
}

TEST(SearchFollowups, WordWildcardRealCorpusParityAndCost)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Tatoeba);
    Nihongo::CorpusAccessPoint corpus(Settings::getMainDatabasePath());
    auto db = corpus.getDatabase();
    const auto start = std::chrono::steady_clock::now();
    corpus.ensureIndexes();
    std::cout << "[WORDS] setup ms="
              << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << "\n";
    for (bool reading : {true, false})
    {
        ASSERT_TRUE(Nihongo::TatoebaSubstring::wordIndexReady(*db, reading));
        for (const std::string &pattern :
             (reading ? std::vector<std::string>{"\xe3\x81\x9f\xe3\x81\xb9%", "%\xe3\x81\x9f\xe3\x81\xb9%",
                                                 "audit-missing%"}
                      : std::vector<std::string>{"\xe9\xa3\x9f%", "%\xe9\xa3\x9f%", "audit-missing%"}))
        {
            std::vector<double> old, fast;
            std::vector<uint32_t> expected;
            for (int round = 0; round < 3; ++round)
            {
                for (int position = 0; position < 2; ++position)
                {
                    const bool accelerated = (round + position) % 2 == 1;
                    const auto began = std::chrono::steady_clock::now();
                    Search::SearchRequest request(pattern);
                    auto result = accelerated ? consumerWords(corpus, pattern, reading)
                                              : originalWords(*db, request.getStringToSearch(),
                                                              request.shouldSearchOnlyGoodExamples(), reading);
                    (accelerated ? fast : old)
                        .push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began)
                                       .count());
                    if (round == 0 && position == 0)
                    {
                        expected = result;
                    }
                    ASSERT_EQ(result, expected);
                }
            }
            std::sort(old.begin(), old.end());
            std::sort(fast.begin(), fast.end());
            std::cout << "[WORDS] reading=" << reading << " rows=" << expected.size()
                      << " scan/consumer p50 ms=" << old[1] << "/" << fast[1] << "\n";
        }
    }
}

TEST(SearchFollowups, GlossWildcardPreservesLanguageCaseDuplicatesAndEdits)
{
    Nihongo::CorpusAccessPoint corpus(":memory:");
    auto db = corpus.getDatabase();
    db->exec(
        "PRAGMA user_version=2; CREATE TABLE GLOSS(ID INTEGER PRIMARY KEY,entry_id INTEGER,gloss TEXT,g_lang TEXT);"
        "INSERT INTO GLOSS VALUES(1,9,'Cat','eng'),(2,3,'cat','eng'),(3,3,'cat','eng'),"
        "(4,2,'catalogue','eng'),(5,5,'Cat','rus'),(6,7,'c_t%','eng'),(7,1,NULL,'eng');");
    JMdictSearchStrategies::GlossaryStrategy consumer(&corpus);
    const auto parity = [&]()
    {
        for (const std::string lang : {"eng", "rus", "absent"})
        {
            for (const std::string pattern : {"cat", "Cat", "ca%", "c_t%", "%cat%", "%", "_", "missing%"})
            {
                Search::SearchRequest request(pattern);
                request.setLanguage(lang);
                const bool wildcard = pattern.find_first_of("%_") != std::string::npos;
                SQLite::Statement query(
                    *db, wildcard ? "SELECT entry_id FROM GLOSS WHERE gloss LIKE ? AND g_lang=? ORDER BY entry_id;"
                                  : "SELECT entry_id FROM GLOSS WHERE gloss=? AND g_lang=?;");
                query.bind(1, pattern);
                query.bind(2, lang);
                std::vector<uint32_t> expected;
                while (query.executeStep())
                {
                    expected.push_back(query.getColumn(0).getUInt());
                }
                EXPECT_EQ(consumer.search(request), expected);
            }
        }
    };
    parity();
    corpus.ensureIndexes();
    parity();
    Search::SearchRequest exact("cat");
    EXPECT_EQ(consumer.search(exact), (std::vector<uint32_t>{3, 3}));
    Search::SearchRequest wildcard("ca*");
    EXPECT_EQ(consumer.search(wildcard), (std::vector<uint32_t>{2, 3, 3, 9}));
    db->exec("UPDATE GLOSS SET gloss='category',g_lang='rus' WHERE ID=1; DELETE FROM GLOSS WHERE ID=2;"
             "INSERT OR REPLACE INTO GLOSS VALUES(3,11,'CAT','eng');");
    parity();
    db->exec("PRAGMA case_sensitive_like=ON;");
    parity();
    db->exec("PRAGMA case_sensitive_like=OFF;");
    db->exec("BEGIN; DROP INDEX idx_gloss_lang_gloss_like;");
    parity();
    db->exec("ROLLBACK;");
    parity();
    db->exec("DROP INDEX idx_gloss_lang_gloss_like; PRAGMA user_version=1002;");
    corpus.ensureIndexes();
    parity();
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_master WHERE name='idx_gloss_lang_gloss_like';").getInt(), 0);
}

TEST(SearchFollowups, GlossPrefixRealCorpusParityAndCost)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
    Nihongo::CorpusAccessPoint corpus(Settings::getMainDatabasePath());
    auto db = corpus.getDatabase();
    const auto started = std::chrono::steady_clock::now();
    corpus.ensureIndexes();
    std::cout << "[GLOSS] setup ms="
              << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() << "\n";
    JMdictSearchStrategies::GlossaryStrategy consumer(&corpus);
    for (const std::string pattern : {"comput%", "a%", "audit-missing%", "%computer%"})
    {
        Search::SearchRequest request(pattern);
        std::vector<double> old, fast;
        std::vector<uint32_t> expected;
        for (int round = 0; round < 3; ++round)
        {
            for (int position = 0; position < 2; ++position)
            {
                const bool accelerated = (round + position) % 2 == 1;
                const auto start = std::chrono::steady_clock::now();
                std::vector<uint32_t> result;
                if (accelerated)
                {
                    result = consumer.search(request);
                }
                else
                {
                    SQLite::Statement query(*db, "SELECT entry_id FROM GLOSS INDEXED BY idx_gloss_lang_gloss WHERE "
                                                 "gloss LIKE ? AND g_lang=? ORDER BY entry_id;");
                    query.bind(1, pattern);
                    query.bind(2, request.getLanguage());
                    while (query.executeStep())
                    {
                        result.push_back(query.getColumn(0).getUInt());
                    }
                }
                (accelerated ? fast : old)
                    .push_back(
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
                if (round == 0 && position == 0)
                {
                    expected = result;
                }
                ASSERT_EQ(result, expected);
            }
        }
        std::sort(old.begin(), old.end());
        std::sort(fast.begin(), fast.end());
        std::cout << "[GLOSS] rows=" << expected.size() << " scan/consumer p50 ms=" << old[1] << "/" << fast[1] << "\n";
    }
}

TEST(SearchFollowups, UpdateRestoresSourceAndPostMergeIndexesWithoutDroppingConstraints)
{
    const auto root =
        std::filesystem::temp_directory_path() /
        ("kaiwa_lifecycle_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    struct Restore
    {
        std::string corpus = Settings::getMainDatabasePath();
        std::filesystem::path path;
        ~Restore()
        {
            Settings::setDatabasePathOverrides(corpus, "");
            for (const std::string file : {"source.db3", "target.db3", "target.db3-wal", "target.db3-shm"})
            {
                std::error_code ec;
                std::filesystem::remove(path / file, ec);
            }
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    } restore{Settings::getMainDatabasePath(), root};
    {
        SQLite::Database source((root / "source.db3").string(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        source.exec("CREATE TABLE WordNetSynonyms(ID INTEGER PRIMARY KEY,wordLemma TEXT,synonymLemma TEXT);"
                    "INSERT INTO WordNetSynonyms VALUES(1,'word','synonym');");
    }
    class Compiler : public BaseDictCompiler
    {
      public:
        bool sawSourceIndex = false;
        explicit Compiler(const std::string &path) : BaseDictCompiler(path)
        {
        }
        UpdateResult compile(bool) override
        {
            return UpdateResult::Success;
        }
        bool drop() override
        {
            return false;
        }
        std::string getSelfName() const override
        {
            return "SQL005_FIXTURE";
        }
        void afterMerge(Nihongo::CorpusBase &corpus) override
        {
            auto db = corpus.getDatabase();
            sawSourceIndex =
                db->execAndGet("SELECT COUNT(*) FROM sqlite_master WHERE name='idx_wordnet_wordlemma';").getInt() == 1;
            db->exec("CREATE TABLE GLOSS(ID INTEGER PRIMARY KEY,entry_id INTEGER,gloss TEXT,g_lang "
                     "TEXT,UNIQUE(g_lang,gloss));"
                     "CREATE INDEX custom_gloss ON GLOSS(entry_id,ID); INSERT INTO GLOSS VALUES(1,2,'meaning','eng');"
                     "CREATE TABLE TatoebaIndices(ID INTEGER PRIMARY KEY,TatoebaID INTEGER,reading TEXT,plain_form "
                     "TEXT,as_written TEXT,good_example INTEGER);"
                     "INSERT INTO TatoebaIndices VALUES(1,2,'read','word','word',1);");
        }

      protected:
        bool createTables() override
        {
            return false;
        }
        bool parseDictionary(const std::string &) override
        {
            return false;
        }
    } compiler((root / "source.db3").string());
    Settings::setDatabasePathOverrides((root / "target.db3").string(), "");
    ASSERT_EQ(DictManagement::updateDictionaryDetailed(&compiler, true), UpdateResult::Success);
    EXPECT_TRUE(compiler.sawSourceIndex);
    Nihongo::CorpusAccessPoint target;
    auto db = target.getDatabase();
    EXPECT_TRUE(Nihongo::TatoebaSubstring::wordIndexReady(*db, true));
    EXPECT_TRUE(Nihongo::TatoebaSubstring::wordIndexReady(*db, false));
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_stat1 WHERE idx='idx_wordnet_wordlemma';").getInt(), 1);
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_stat1 WHERE idx='TatoebaReadings_like';").getInt(), 1);
    ASSERT_TRUE(DictManagement::reindexDatabases());
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_master WHERE name='custom_gloss';").getInt(), 1);
    EXPECT_THROW(db->exec("INSERT INTO GLOSS VALUES(2,3,'meaning','eng');"), SQLite::Exception);
    const auto before = db->execAndGet("PRAGMA schema_version;").getInt();
    target.ensureIndexes();
    EXPECT_EQ(db->execAndGet("PRAGMA schema_version;").getInt(), before);
    db->exec("PRAGMA user_version=1002; DROP INDEX idx_wordnet_wordlemma;");
    EXPECT_TRUE(DictManagement::reindexDatabases());
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_master WHERE name='idx_wordnet_wordlemma';").getInt(), 0);
}

TEST(SearchFollowups, OptionalMalformedTableDoesNotPreventOtherIndexHealing)
{
    Nihongo::CorpusAccessPoint corpus(":memory:");
    auto db = corpus.getDatabase();
    db->exec("CREATE TABLE WordNetSynonyms(ID INTEGER);"
             "CREATE TABLE GLOSS(ID INTEGER PRIMARY KEY,entry_id INTEGER,gloss TEXT,g_lang TEXT);"
             "INSERT INTO GLOSS VALUES(1,2,'test','eng');");
    corpus.ensureIndexes();
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_master WHERE name='idx_gloss_lang_gloss_like';").getInt(), 1);
    EXPECT_EQ(db->execAndGet("SELECT COUNT(*) FROM sqlite_stat1 WHERE tbl='GLOSS';").getInt(), 3);
}

TEST(SearchFollowups, RequestTraceCountsCacheMissesAndLockOwnership)
{
    const bool traced = Kaiwa::Metrics::sqlTraceEnabled();
    Nihongo::CorpusAccessPoint corpus(":memory:");
    auto db = corpus.getDatabase();
    Nihongo::PreparedStatementCache cache;
    std::mutex mutex;
    Kaiwa::Metrics::SqlRequestScope scope("trace-contract");
    for (int i = 0; i < 3; ++i)
    {
        Kaiwa::Metrics::SqlLock held(mutex);
        auto &query = cache.get(*db, "SELECT 1;");
        ASSERT_TRUE(query.executeStep());
        EXPECT_EQ(query.getColumn(0).getInt(), 1);
    }
    const auto metrics = scope.metrics();
    EXPECT_EQ(metrics.statements, traced ? 3 : 0);
    EXPECT_EQ(metrics.cachedPrepares, traced ? 1 : 0);
    if (traced)
    {
        EXPECT_GT(metrics.prepareNanos, 0);
        EXPECT_GT(metrics.lockHeldNanos, 0);
    }
    else
    {
        EXPECT_EQ(metrics.prepareNanos, 0);
        EXPECT_EQ(metrics.lockHeldNanos, 0);
        EXPECT_EQ(metrics.profileNanos, 0);
    }
    // A moved handle owns one hold, and scope nesting must not double-count.
    {
        Kaiwa::Metrics::SqlRequestScope child("nested");
        Kaiwa::Metrics::SqlLock first(mutex);
        auto moved = std::move(first);
        db->exec("SELECT 2;");
    }
    EXPECT_EQ(scope.metrics().statements, traced ? 4 : 0);
    SQLite::Statement deferred(*db, "SELECT 3;");
    {
        Kaiwa::Metrics::SqlRequestScope earlier("earlier-cursor");
        ASSERT_TRUE(deferred.executeStep());
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    {
        Kaiwa::Metrics::SqlRequestScope later("later-cursor-reset");
        deferred.reset();
        EXPECT_EQ(later.metrics().statements, 0);
        EXPECT_EQ(later.metrics().profileNanos, 0) << "A previous request's idle cursor is not this request's SQL time";
    }
}

TEST(SearchFollowups, RequestTraceRealConsumersColdAndWarm)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Tatoeba);
    const bool traced = Kaiwa::Metrics::sqlTraceEnabled();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    bool ready = false;
    while (!ready && std::chrono::steady_clock::now() < deadline)
    {
        {
            auto handle = SnippetProcessor::get().lockSearch();
            ready = static_cast<bool>(handle);
        }
        if (!ready)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    ASSERT_TRUE(ready);
    const std::string term = "I"; // Exact English meaning supplies the full 64-entry window.
    std::vector<uint32_t> previous;
    uint64_t coldPrepares = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        Kaiwa::Metrics::SqlRequestScope scope(pass ? "dictionary-64-warm" : "dictionary-64-cold");
        auto handle = SnippetProcessor::get().lockSearch();
        auto &search = *handle;
        auto ids = search.jmdict->id_by_reading(term);
        const auto written = search.jmdict->id_by_kanji(term);
        const auto gloss = search.jmdict->id_by_glossary(term);
        ids.insert(ids.end(), written.begin(), written.end());
        ids.insert(ids.end(), gloss.begin(), gloss.end());
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        if (ids.size() > 64)
        {
            ids.resize(64);
        }
        ASSERT_EQ(ids.size(), 64);
        if (pass)
        {
            EXPECT_EQ(ids, previous);
        }
        else
        {
            previous = ids;
        }
        for (auto id : ids)
        {
            WordInfo word(id, false);
            EXPECT_EQ(word.getId(), id);
            EXPECT_FALSE(word.getReadings().empty());
        }
        const auto m = scope.metrics();
        std::cout << (pass ? "warm" : "cold") << " dictionary rows=" << ids.size() << " statements=" << m.statements
                  << " cached_prepares=" << m.cachedPrepares << " prepare_ns=" << m.prepareNanos
                  << " profile_ns=" << m.profileNanos << '\n';
        if (pass)
        {
            EXPECT_LE(m.cachedPrepares, coldPrepares);
        }
        else
        {
            coldPrepares = m.cachedPrepares;
        }
    }
    const std::string word = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b";
    for (bool examples : {false, true})
    {
        Kaiwa::Metrics::SqlRequestScope scope(examples ? "card-with-examples" : "card-without-examples");
        auto handle = SnippetProcessor::get().lockSearch();
        auto &search = *handle;
        const auto info = buildSnippetCard(search, word, examples);
        ASSERT_TRUE(info.ok);
        const auto details = buildCardDetails(search, word, info);
        ASSERT_TRUE(details);
        const auto m = scope.metrics();
        std::cout << "card examples=" << examples << " statements=" << m.statements
                  << " cached_prepares=" << m.cachedPrepares << " prepare_ns=" << m.prepareNanos
                  << " profile_ns=" << m.profileNanos << '\n';
        if (traced)
        {
            EXPECT_GT(m.statements, 0);
        }
        else
        {
            EXPECT_EQ(m.statements, 0);
        }
    }
    if (SnippetProcessor::exists())
    {
        SnippetProcessor::get().stop();
    }
}
