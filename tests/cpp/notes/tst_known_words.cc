/**
 * @file tst_known_words.cc
 * @brief The known-word set: Anki's study items and the word list, each
 *        alone, both, and neither (spec 032 T059).
 *
 * The databases are made in a temporary folder. The word list holds JMdict
 * ids, expanded through the corpus, so that half skips without JMdict.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "dict_search.hh"
#include "known_words.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <filesystem>
#include <string>

namespace
{
// UTF-8 as escapes, as in tst_snippet_ranking.cc.
constexpr const char *kNeko = "\xe7\x8c\xab";                                  // 猫
constexpr const char *kNekoReading = "\xe3\x81\xad\xe3\x81\x93";               // ねこ
constexpr const char *kTaberu = "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b";        // 食べる
constexpr const char *kTaberuReading = "\xe3\x81\x9f\xe3\x81\xb9\xe3\x82\x8b"; // たべる

class KnownWordsTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        dir = std::filesystem::temp_directory_path() / "kaiwa_known_words_test";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
    }

    void TearDown() override
    {
        std::error_code ignored;
        std::filesystem::remove_all(dir, ignored);
    }

    std::string anki() const
    {
        const auto path = (dir / "ankiconnect.db3").string();
        SQLite::Database db(path, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        db.exec("CREATE TABLE IF NOT EXISTS study_items (surface TEXT, reading TEXT);");
        SQLite::Statement insert(db, "INSERT INTO study_items(surface, reading) VALUES (?, ?);");
        insert.bind(1, kNeko);
        insert.bind(2, kNekoReading);
        insert.exec();
        return path;
    }

    std::string wordList(uint32_t jmid) const
    {
        const auto path = (dir / "userdict.db3").string();
        SQLite::Database db(path, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        db.exec("CREATE TABLE IF NOT EXISTS WordList (ID INTEGER PRIMARY KEY AUTOINCREMENT, jmid TEXT UNIQUE, "
                "USERID INTEGER);");
        SQLite::Statement insert(db, "INSERT INTO WordList(jmid, USERID) VALUES (?, 0);");
        insert.bind(1, std::to_string(jmid));
        insert.exec();
        return path;
    }

    std::string missing(const char *name) const
    {
        return (dir / name).string();
    }

    std::filesystem::path dir;
};
} // namespace

TEST_F(KnownWordsTest, AnkiOnly)
{
    Notes::KnownWords known;
    known.build({anki(), missing("userdict.db3")});
    EXPECT_TRUE(known.contains(kNeko));
    EXPECT_TRUE(known.contains(kNekoReading));
    EXPECT_EQ(known.size(), 2U);
}

TEST_F(KnownWordsTest, ListOnly)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
    const auto ids = Search::DictSearch::sharedInstance()->jmdict->id_by_kanji(kTaberu);
    ASSERT_FALSE(ids.empty());
    Notes::KnownWords known;
    known.build({missing("ankiconnect.db3"), wordList(ids.front())});
    EXPECT_TRUE(known.contains(kTaberu));
    EXPECT_TRUE(known.contains(kTaberuReading));
    EXPECT_FALSE(known.contains(kNeko));
}

TEST_F(KnownWordsTest, Both)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
    const auto ids = Search::DictSearch::sharedInstance()->jmdict->id_by_kanji(kTaberu);
    ASSERT_FALSE(ids.empty());
    Notes::KnownWords known;
    known.build({anki(), wordList(ids.front())});
    EXPECT_TRUE(known.contains(kNeko));
    EXPECT_TRUE(known.contains(kTaberu));
    // And a refresh reads them again: a word added since is known after it.
    SQLite::Database db((dir / "ankiconnect.db3").string(), SQLite::OPEN_READWRITE);
    db.exec("INSERT INTO study_items(surface, reading) VALUES ('\xe7\x8a\xac', '\xe3\x81\x84\xe3\x81\xac');"); // 犬
    EXPECT_FALSE(known.contains("\xe7\x8a\xac"));
    known.refresh();
    EXPECT_TRUE(known.contains("\xe7\x8a\xac"));
}

TEST_F(KnownWordsTest, NeitherIsAnEmptySetNotAnError)
{
    Notes::KnownWords known;
    known.build({missing("ankiconnect.db3"), missing("userdict.db3")});
    EXPECT_TRUE(known.empty());
    EXPECT_FALSE(known.contains(kNeko));
}
