/**
 * @file tst_engine_tables.cc
 * @brief The engine's tables ride in the corpus (spec 038 US3,
 *        contracts/engine-tables.md).
 *
 * The surface index the analyser walks and the map of every JMdict word the
 * scan asks about were built at every start: most of the 12.7 s a one-off
 * command took. They are derived once now, when the corpus is built, and
 * read at start. What can go wrong is what these cases hold: a table that
 * answers differently from the SQL it replaces, and a corpus whose tables
 * are not its own being used anyway.
 *
 * Each case writes its own corpus, in a folder of its own: the engine keeps
 * what it read per corpus file for the life of the process. The one case on
 * the real corpus, JmdictSurfacesAgreeWithTheCorpus, skips without JMdict.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "dict_search.hh"
#include "dicts/corpus_base.hh"
#include "dicts/engine_tables.hh"
#include "nihongo/search/impl/jmdict_surfaces.hh"
#include "nihongo/unidic_entry.hh"
#include "settings/manager.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace Tables = DictManagement::EngineTables;

namespace
{
/// A UniDic row, as the import writes the columns the tables read.
struct UniDicRow
{
    int32_t id;
    const char *surface;
    int32_t left;
    int32_t right;
    int32_t cost;
    const char *lemma;
    const char *reading;
    const char *pos1;
    const char *conjugationType;
    const char *conjugationForm;
};

const std::vector<UniDicRow> kUniDic = {
    {1, "勉強", 10, 10, 3000, "勉強", "ベンキョウ", "名詞", "", ""},
    {2, "勉強", 11, 11, 3500, "勉強", "ベンキョウ", "名詞", "", ""},
    // A dearer row of contexts the surface already has: not kept.
    {3, "勉強", 10, 10, 4000, "勉強", "ベンキョウ", "名詞", "", ""},
    {4, "勉", 12, 12, 9000, "勉", "ベン", "名詞", "", ""},
    {5, "し", 20, 21, 1000, "為る", "スル", "動詞", "サ行変格", "連用形-一般"},
    {6, "し", 22, 22, 2000, "し", "シ", "助詞", "", ""},
    {7, "て", 30, 30, 500, "て", "テ", "助詞", "", ""},
    // The same contexts at the same cost: the lower ID is the one kept.
    {8, "て", 30, 30, 500, "手", "テ", "名詞", "", ""},
    {9, "い", 40, 40, 800, "居る", "イル", "動詞", "上一段-ア行", "連用形-一般"},
    {10, "ます", 50, 50, 300, "ます", "マス", "助動詞", "助動詞-マス", "終止形-一般"},
};

/// A keb or reb of an entry, with its irregularity and priority marks.
struct FormRow
{
    const char *text;
    const char *entry; ///< as the corpus stores it: text, so 1000 sorts before 999
    const char *inf;   ///< null: none
    const char *pri;   ///< null: none
};

const std::vector<FormRow> kKanji = {
    {"勉強", "1000", nullptr, "ichi1"}, {"勉強", "2000", "iK", nullptr}, // irregular: last
    {"手", "999", nullptr, nullptr},    {"手", "1000", nullptr, nullptr},
    {"手", "3000", nullptr, "news1"}, // prioritised: first
};

const std::vector<FormRow> kReadings = {
    {"べんきょう", "1000", nullptr, "ichi1"}, {"べんきょう", "2000", nullptr, nullptr},
    {"て", "3000", nullptr, "ichi1"},         {"て", "999", "ok", nullptr},
    {"手", "4000", nullptr, nullptr}, // a reb that is also a keb: one surface, both lists
};

using PrefixRow = std::tuple<std::size_t, int32_t, int32_t, int32_t>;

/// What the analyser's index must answer at the start of @p text, by the SQL
/// it replaced: each surface that is a codepoint prefix of the text, each of
/// its distinct contexts at their lowest cost.
std::vector<PrefixRow> prefixRowsBySql(SQLite::Database &db, const std::string &text)
{
    std::vector<PrefixRow> out;
    SQLite::Statement q(db, "SELECT CAST(left_id AS INTEGER), CAST(right_id AS INTEGER), MIN(CAST(cost AS INTEGER)) "
                            "FROM UniDic WHERE surface = ? GROUP BY 1, 2;");
    std::size_t bytes = 0;
    for (std::size_t length = 1; length <= 20 && bytes < text.size(); ++length)
    {
        const auto lead = static_cast<uint8_t>(text[bytes]);
        bytes += lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        q.reset();
        q.bind(1, text.substr(0, bytes));
        while (q.executeStep())
        {
            out.emplace_back(length, q.getColumn(0).getInt(), q.getColumn(1).getInt(), q.getColumn(2).getInt());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<PrefixRow> prefixRowsByIndex(Search::DictSearch::UNIDICT &unidic, const std::string &text)
{
    std::vector<PrefixRow> out;
    for (const Search::UniDicPrefixRow &row : unidic.common_prefix_rows(text))
    {
        out.emplace_back(row.codepoints, row.left_id, row.right_id, row.cost);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::uint32_t> listOf(std::span<const std::uint32_t> ids)
{
    return {ids.begin(), ids.end()};
}

class EngineTables : public ::testing::Test
{
  protected:
    std::filesystem::path dir_;
    std::string previousCorpus_;

    void SetUp() override
    {
        dir_ = std::filesystem::temp_directory_path() / "kaiwa_engine_tables" /
               ::testing::UnitTest::GetInstance()->current_test_info()->name();
        std::filesystem::remove_all(dir_);
        std::filesystem::create_directories(dir_);
        previousCorpus_ = Settings::getMainDatabasePath();
    }

    void TearDown() override
    {
        // Back to the corpus the run was given (tests/main.cc --corpus), not
        // to none.
        Settings::setDatabasePathOverrides(previousCorpus_, "");
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }

    /// A corpus with UniDic and JMdict's two form tables, in the real
    /// schema's columns, and no engine tables.
    std::string writeCorpus(const std::string &name) const
    {
        const std::string file = (dir_ / name).string();
        SQLite::Database db(file, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        db.exec("CREATE TABLE UniDic(ID INT, surface TEXT, left_id TEXT, right_id TEXT, cost TEXT, POS1 TEXT, "
                "conjugation_type TEXT, conjugation_form TEXT, lemma_reading TEXT, lemma TEXT);");
        db.exec("CREATE INDEX idx_unidic_surface ON UniDic(surface);");
        SQLite::Statement unidic(db, "INSERT INTO UniDic(ID, surface, left_id, right_id, cost, POS1, "
                                     "conjugation_type, conjugation_form, lemma_reading, lemma) "
                                     "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?);");
        for (const UniDicRow &r : kUniDic)
        {
            unidic.reset();
            unidic.bind(1, r.id);
            unidic.bind(2, r.surface);
            unidic.bind(3, std::to_string(r.left));
            unidic.bind(4, std::to_string(r.right));
            unidic.bind(5, std::to_string(r.cost));
            unidic.bind(6, r.pos1);
            unidic.bind(7, r.conjugationType);
            unidic.bind(8, r.conjugationForm);
            unidic.bind(9, r.reading);
            unidic.bind(10, r.lemma);
            unidic.exec();
        }
        const auto writeForms = [&db](const char *table, const char *text, const char *inf, const char *pri,
                                      const std::vector<FormRow> &rows)
        {
            db.exec(std::string("CREATE TABLE ") + table + "(ID INT, entry_id TEXT, " + text + " TEXT, " + inf +
                    " TEXT, " + pri + " TEXT);");
            SQLite::Statement insert(db, std::string("INSERT INTO ") + table + "(ID, entry_id, " + text + ", " + inf +
                                             ", " + pri + ") VALUES(?, ?, ?, ?, ?);");
            int32_t id = 0;
            for (const FormRow &r : rows)
            {
                insert.reset();
                insert.bind(1, ++id);
                insert.bind(2, r.entry);
                insert.bind(3, r.text);
                for (const auto &[column, value] : {std::pair{4, r.inf}, std::pair{5, r.pri}})
                {
                    if (value != nullptr)
                    {
                        insert.bind(column, value);
                    }
                    else
                    {
                        insert.bind(column); // NULL
                    }
                }
                insert.exec();
            }
        };
        writeForms("KanjiElement", "keb", "ke_inf", "ke_pri", kKanji);
        writeForms("ReadElement", "reb", "re_inf", "re_pri", kReadings);
        return file;
    }
};
} // namespace

// ──────────────────────────────────────────────────────────────────────
// T006: written, read back byte for byte, and refused with the reason.
// ──────────────────────────────────────────────────────────────────────
TEST_F(EngineTables, RoundTripAndRefusal)
{
    SQLite::Database db(writeCorpus("corpus.db3"), SQLite::OPEN_READWRITE);
    EXPECT_TRUE(Tables::needed(db));
    EXPECT_EQ(Tables::whyUnusable(db), "the corpus has no engine tables");

    std::string why;
    ASSERT_TRUE(Tables::derive(db, why)) << why;
    EXPECT_EQ(Tables::whyUnusable(db), "");

    const auto manifest = Tables::read(db, Tables::kManifest);
    const auto unidic = Tables::read(db, Tables::kUniDicSurfaces);
    const auto jmdict = Tables::read(db, Tables::kJmdictSurfaces);
    ASSERT_TRUE(manifest && unidic && jmdict);
    EXPECT_EQ(unidic->substr(0, 4), "KLS1");
    EXPECT_EQ(jmdict->substr(0, 4), "KLJ1");
    // The highest rowid of each table the tables come from.
    for (const char *line : {"format=1\n", "UniDic=10\n", "KanjiElement=5\n", "ReadElement=5\n"})
    {
        EXPECT_NE(manifest->find(line), std::string::npos) << line << " in\n" << *manifest;
    }

    // Derived again from the same dictionaries, the same bytes.
    ASSERT_TRUE(Tables::derive(db, why)) << why;
    EXPECT_TRUE(Tables::read(db, Tables::kUniDicSurfaces) == unidic);
    EXPECT_TRUE(Tables::read(db, Tables::kJmdictSurfaces) == jmdict);

    // A damaged blob is refused by its reader, never read short.
    EXPECT_THROW((void)Search::JmdictSurfaces::fromBlob(jmdict->substr(0, jmdict->size() - 1)), std::runtime_error);
    EXPECT_THROW((void)Search::JmdictSurfaces::fromBlob("KLJ2" + jmdict->substr(4)), std::runtime_error);
    EXPECT_NO_THROW((void)Search::JmdictSurfaces::fromBlob(*jmdict));

    // A row missing.
    db.exec("DELETE FROM EngineTables WHERE name = 'jmdict.surfaces';");
    EXPECT_EQ(Tables::whyUnusable(db), "the corpus's engine tables lack jmdict.surfaces");
    ASSERT_TRUE(Tables::derive(db, why)) << why;

    // Tables of another format.
    {
        std::string foreign = *Tables::read(db, Tables::kManifest);
        foreign.replace(foreign.find("format=1"), 8, "format=2");
        SQLite::Statement put(db, "UPDATE EngineTables SET bytes = ? WHERE name = 'manifest';");
        put.bind(1, foreign.data(), static_cast<int32_t>(foreign.size()));
        put.exec();
    }
    EXPECT_EQ(Tables::whyUnusable(db), "the corpus's engine tables are of another format");
    ASSERT_TRUE(Tables::derive(db, why)) << why;

    // A dictionary changed after the tables were derived.
    db.exec("INSERT INTO UniDic(ID, surface, left_id, right_id, cost) VALUES(11, '猫', '60', '60', '4000');");
    EXPECT_EQ(Tables::whyUnusable(db), "the dictionaries changed since the engine tables were derived (UniDic)");

    db.exec("DROP TABLE EngineTables;");
    EXPECT_EQ(Tables::whyUnusable(db), "the corpus has no engine tables");
}

// ──────────────────────────────────────────────────────────────────────
// T007: the analyser's index, read from the blob, answers what the SQL did.
// ──────────────────────────────────────────────────────────────────────
TEST_F(EngineTables, SurfaceCostsRoundTrip)
{
    const std::string file = writeCorpus("corpus.db3");
    {
        SQLite::Database db(file, SQLite::OPEN_READWRITE);
        std::string why;
        ASSERT_TRUE(Tables::derive(db, why)) << why;
    }
    Nihongo::CorpusAccessPoint corpus(file);
    Search::DictSearch::UNIDICT unidic(&corpus);
    SQLite::Database db(file, SQLite::OPEN_READONLY);

    // At every position of the line, as the lattice asks.
    const std::string line = "勉強しています";
    for (std::size_t at = 0; at < line.size(); at += 3) // every character here is three bytes
    {
        const std::string rest = line.substr(at);
        EXPECT_EQ(prefixRowsByIndex(unidic, rest), prefixRowsBySql(db, rest)) << rest;
    }

    // The values themselves: 勉 once, 勉強 in its two contexts, each at its
    // cheaper cost.
    EXPECT_EQ(prefixRowsByIndex(unidic, line),
              (std::vector<PrefixRow>{{1, 12, 12, 9000}, {2, 10, 10, 3000}, {2, 11, 11, 3500}}));
    EXPECT_EQ(unidic.common_prefix_costs(line),
              (std::vector<std::pair<std::size_t, std::int32_t>>{{1, 9000}, {2, 3000}}));
    EXPECT_TRUE(unidic.common_prefix_rows("猫です").empty());

    // T028: each row's word, as the query chose it - the cheapest row of the
    // contexts, the lower ID of two at one cost (て, not 手).
    const auto te = unidic.morpheme_by_contexts("て", 30, 30);
    ASSERT_TRUE(te.has_value());
    EXPECT_EQ(te->lemma, "て");
    EXPECT_EQ(te->pos1, "助詞");
    const auto benkyou = unidic.morpheme_by_contexts("勉強", 10, 10);
    ASSERT_TRUE(benkyou.has_value());
    EXPECT_EQ(benkyou->cost, 3000);
    EXPECT_EQ(benkyou->lemma_reading, "ベンキョウ");
    const auto shi = unidic.morpheme_by_contexts("し", 20, 21);
    ASSERT_TRUE(shi.has_value());
    EXPECT_EQ(shi->lemma, "為る");
    EXPECT_EQ(shi->conjugation_type, "サ行変格");
    EXPECT_EQ(shi->conjugation_form, "連用形-一般");
    EXPECT_FALSE(unidic.morpheme_by_contexts("勉強", 99, 99).has_value());
    EXPECT_FALSE(unidic.morpheme_by_contexts("猫", 10, 10).has_value());
}

TEST_F(EngineTables, SurfaceCostsAgreeWithTheCorpus)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::UniDic);
    const auto search = std::make_unique<Search::DictSearch>();
    ASSERT_EQ(search->engineRefusal(), "") << "derive them: kaiwa_cli dict derive-tables";
    SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);

    // Every position of lines of kanji, kana, katakana, Latin and digits.
    std::size_t positions = 0;
    for (const std::string line : {"日本語を勉強しています", "昨日は雨が降っていたので、家で本を読みました。",
                                   "コンピューターのＡＢＣとabc、123円"})
    {
        for (std::size_t at = 0; at < line.size(); ++positions)
        {
            const std::string rest = line.substr(at);
            EXPECT_EQ(prefixRowsByIndex(*search->unidict, rest), prefixRowsBySql(db, rest)) << rest;
            const auto lead = static_cast<uint8_t>(line[at]);
            at += lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        }
    }
    EXPECT_EQ(positions, 54u); // 11 + 23 + 20 characters

    // T028: every row those lines reach gives the word the query gave.
    SQLite::Statement query(db, "SELECT lemma, lemma_reading, POS1, conjugation_type, conjugation_form, "
                                "CAST(cost AS INTEGER) FROM UniDic WHERE surface = ? AND CAST(left_id AS INTEGER) = ? "
                                "AND CAST(right_id AS INTEGER) = ? ORDER BY CAST(cost AS INTEGER), ID LIMIT 1;");
    std::size_t rows = 0;
    for (const std::string line : {"日本語を勉強しています", "昨日は雨が降っていたので、家で本を読みました。"})
    {
        for (std::size_t at = 0; at < line.size(); at += 3)
        {
            const std::string rest = line.substr(at);
            for (const Search::UniDicPrefixRow &row : search->unidict->common_prefix_rows(rest))
            {
                std::size_t bytes = 0;
                for (std::size_t n = 0; n < row.codepoints; ++n)
                {
                    const auto lead = static_cast<uint8_t>(rest[bytes]);
                    bytes += lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
                }
                const std::string surface = rest.substr(0, bytes);
                const auto kept = search->unidict->morpheme_by_contexts(surface, row.left_id, row.right_id);
                ASSERT_TRUE(kept.has_value()) << surface;
                query.reset();
                query.bind(1, surface);
                query.bind(2, row.left_id);
                query.bind(3, row.right_id);
                ASSERT_TRUE(query.executeStep()) << surface;
                EXPECT_EQ(kept->lemma, query.getColumn(0).getString()) << surface;
                EXPECT_EQ(kept->lemma_reading, query.getColumn(1).getString()) << surface;
                EXPECT_EQ(kept->pos1, query.getColumn(2).getString()) << surface;
                EXPECT_EQ(kept->conjugation_type, query.getColumn(3).getString()) << surface;
                EXPECT_EQ(kept->conjugation_form, query.getColumn(4).getString()) << surface;
                EXPECT_EQ(kept->cost, query.getColumn(5).getInt()) << surface;
                ++rows;
            }
        }
    }
    EXPECT_GT(rows, 100u);
}

// ──────────────────────────────────────────────────────────────────────
// T008: the JMdict map gives each word's entries in id_by_kanji's and
// id_by_reading's order.
// ──────────────────────────────────────────────────────────────────────
TEST_F(EngineTables, JmdictSurfacesAgreeWithSql)
{
    const std::string file = writeCorpus("corpus.db3");
    {
        SQLite::Database db(file, SQLite::OPEN_READWRITE);
        std::string why;
        ASSERT_TRUE(Tables::derive(db, why)) << why;
    }
    Nihongo::CorpusAccessPoint corpus(file);
    Search::DictSearch::JMDICT jmdict(&corpus);
    const auto map = jmdict.surfaceMap();
    ASSERT_NE(map, nullptr);

    for (const char *surface : {"勉強", "手", "べんきょう", "て"})
    {
        const auto at = map->find(surface);
        ASSERT_TRUE(at.has_value()) << surface;
        EXPECT_EQ(listOf(map->kanjiEntries(*at)), jmdict.id_by_kanji(surface)) << surface;
        EXPECT_EQ(listOf(map->readingEntries(*at)), jmdict.id_by_reading(surface)) << surface;
    }
    // The order spelled out: prioritised first, irregular last, and the ids
    // compared as the text they are stored as.
    EXPECT_EQ(listOf(map->kanjiEntries(*map->find("手"))), (std::vector<std::uint32_t>{3000, 1000, 999}));
    EXPECT_EQ(listOf(map->kanjiEntries(*map->find("勉強"))), (std::vector<std::uint32_t>{1000, 2000}));
    EXPECT_EQ(listOf(map->readingEntries(*map->find("て"))), (std::vector<std::uint32_t>{3000, 999}));
    EXPECT_EQ(listOf(map->readingEntries(*map->find("手"))), (std::vector<std::uint32_t>{4000}));

    EXPECT_FALSE(map->find("ぬぬぬ").has_value());
    EXPECT_FALSE(map->find("").has_value());
}

TEST_F(EngineTables, JmdictSurfacesAgreeWithTheCorpus)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
    const auto search = std::make_unique<Search::DictSearch>();
    ASSERT_EQ(search->engineRefusal(), "") << "derive them: kaiwa_cli dict derive-tables";
    const auto map = search->jmdict->surfaceMap();
    ASSERT_NE(map, nullptr);

    // Every 997th keb and reb, 200 of each: spread over the tables, the same
    // every run.
    SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
    const auto sample = [&db](const char *sql)
    {
        std::vector<std::string> out;
        SQLite::Statement q(db, sql);
        while (q.executeStep())
        {
            out.push_back(q.getColumn(0).getString());
        }
        return out;
    };
    const auto kebs = sample("SELECT keb FROM KanjiElement WHERE rowid % 997 = 0 LIMIT 200;");
    const auto rebs = sample("SELECT reb FROM ReadElement WHERE rowid % 997 = 0 LIMIT 200;");
    ASSERT_EQ(kebs.size(), 200u);
    ASSERT_EQ(rebs.size(), 200u);
    for (const std::string &keb : kebs)
    {
        const auto at = map->find(keb);
        ASSERT_TRUE(at.has_value()) << keb;
        EXPECT_EQ(listOf(map->kanjiEntries(*at)), search->jmdict->id_by_kanji(keb)) << keb;
    }
    for (const std::string &reb : rebs)
    {
        const auto at = map->find(reb);
        ASSERT_TRUE(at.has_value()) << reb;
        EXPECT_EQ(listOf(map->readingEntries(*at)), search->jmdict->id_by_reading(reb)) << reb;
    }
    EXPECT_FALSE(map->find("ぬぬぬぬぬ").has_value());
}

// ──────────────────────────────────────────────────────────────────────
// T010: a corpus from before spec 038 is refused, by name, and nothing is
// built in place of its tables.
// ──────────────────────────────────────────────────────────────────────
TEST_F(EngineTables, AnOlderCorpusIsRefused)
{
    const std::string file = writeCorpus("older.db3");
    EXPECT_EQ(Tables::corpusRefusal(file), "the corpus has no engine tables");
    const std::string message = Tables::refusalMessage(Tables::corpusRefusal(file));
    for (const char *says :
         {"the corpus has no engine tables", "newer corpus", "dict fetch-corpus", "dict derive-tables"})
    {
        EXPECT_NE(message.find(says), std::string::npos) << says << " in: " << message;
    }

    Settings::setDatabasePathOverrides(file, "");
    {
        Search::DictSearch search;
        EXPECT_EQ(search.engineRefusal(), "the corpus has no engine tables");
        EXPECT_EQ(search.jmdict->surfaceMap(), nullptr);
        EXPECT_TRUE(search.unidict->common_prefix_rows("勉強").empty());
    }

    // A corpus without the dictionaries has nothing to derive from, and is
    // not refused for lacking the tables.
    const std::string bare = (dir_ / "bare.db3").string();
    {
        SQLite::Database db(bare, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        db.exec("CREATE TABLE Other(x TEXT);");
    }
    EXPECT_EQ(Tables::corpusRefusal(bare), "");
}
