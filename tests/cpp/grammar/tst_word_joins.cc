/**
 * @file tst_word_joins.cc
 * @brief UniDic's joining costs reduced for the corpus (spec 033 T007;
 *        contracts/corpus-joins.md), on a matrix small enough to check by hand.
 */
#include <gtest/gtest.h>

#include <SQLiteCpp/SQLiteCpp.h>

#include "dicts/unidic_joins.hh"
#include "dicts/unidic_unknown.hh"

#include <string>
#include <vector>

namespace WJ = DictManagement::WordJoins;

namespace
{
/// Three right contexts by four left ones; cost(right r, left l) = 10 r + l.
WJ::Matrix sample()
{
    WJ::Matrix m;
    m.rightContexts = 3;
    m.leftContexts = 4;
    m.costs.resize(12);
    for (std::size_t l = 0; l < 4; ++l)
    {
        for (std::size_t r = 0; r < 3; ++r)
        {
            m.costs[l * 3 + r] = static_cast<std::int16_t>(10 * r + l);
        }
    }
    return m;
}
} // namespace

TEST(UniDictCompilerTest, JoiningTablesAreWrittenAndReadBack)
{
    // The tables of tst_joins_tables.cc's matrix (the arithmetic is tested
    // there, with the analyser): left 3 and right 2 kept, the rest grouped.
    const WJ::Tables t =
        WJ::derive(sample(), {"", "verb", "verb", "noun"}, {"", "noun", "noun"}, {0, 1, 0, 9}, {0, 0, 5}, 1);

    // Written and read back, as the contract lays them out.
    SQLite::Database db(":memory:", SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    ASSERT_TRUE(WJ::write(db, t));
    WJ::Tables back;
    std::string why;
    ASSERT_TRUE(WJ::read(db, back, why)) << why;
    EXPECT_EQ(back.groupCosts, t.groupCosts);
    EXPECT_EQ(back.leftGroup, t.leftGroup);
    EXPECT_EQ(back.rightGroup, t.rightGroup);
    EXPECT_EQ(back.cost(2, 3), 23);
    EXPECT_EQ(back.cost(1, 1), 17);
    // The group costs are one BLOB of little-endian int16, right x left.
    SQLite::Statement blob(db, "SELECT right_groups, left_groups, length(costs) FROM UniDicGroupCost;");
    ASSERT_TRUE(blob.executeStep());
    EXPECT_EQ(blob.getColumn(2).getInt(), blob.getColumn(0).getInt() * blob.getColumn(1).getInt() * 2);
}

// The reader refuses tables that do not fit together, and says why.
TEST(UniDictCompilerTest, JoiningTablesThatDoNotFitAreRefused)
{
    const WJ::Matrix m = sample();
    const WJ::Tables t = WJ::derive(m, {"", "a", "a", "b"}, {"", "c", "c"}, {}, {}, 0);
    SQLite::Database db(":memory:", SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    ASSERT_TRUE(WJ::write(db, t));
    db.exec("UPDATE UniDicGroupCost SET costs = x'0000';");
    WJ::Tables back;
    std::string why;
    EXPECT_FALSE(WJ::read(db, back, why));
    EXPECT_FALSE(why.empty());
    EXPECT_TRUE(back.empty());
}

// UniDic's unk.def into UniDicUnknown and back (spec 034 T012): a row per
// line, the part of speech joined without its '*' fields, comments and
// malformed lines left out.
TEST(UniDictCompilerTest, UnknownRowsAreDerived)
{
    const std::string unkDef = "# a comment\n"
                               "KATAKANA,14643,14497,5001,名詞,普通名詞,一般,*,*,*\r\n"
                               "ALPHA,6367,2250,8343,感動詞,一般,*,*,*,*\n"
                               "NUMERIC,8070,x,6895,名詞,数詞,*,*,*,*\n"
                               "SPACE,5879,8940,1986,空白,*,*,*,*,*\n";
    std::size_t skipped = 0;
    const auto rows = DictManagement::UnknownWords::parse(unkDef, &skipped);
    ASSERT_EQ(rows.size(), 3u);
    EXPECT_EQ(skipped, 1u);
    EXPECT_EQ(rows[0].className, "KATAKANA");
    EXPECT_EQ(rows[0].leftId, 14643);
    EXPECT_EQ(rows[0].rightId, 14497);
    EXPECT_EQ(rows[0].cost, 5001);
    EXPECT_EQ(rows[0].pos, "名詞-普通名詞-一般");
    EXPECT_EQ(rows[2].pos, "空白");

    SQLite::Database db(":memory:", SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    EXPECT_TRUE(DictManagement::UnknownWords::read(db).empty());
    ASSERT_TRUE(DictManagement::UnknownWords::write(db, rows));
    const auto back = DictManagement::UnknownWords::read(db);
    ASSERT_EQ(back.size(), 3u);
    EXPECT_EQ(back[1].className, "ALPHA");
    EXPECT_EQ(back[1].cost, 8343);
    EXPECT_EQ(back[1].pos, "感動詞-一般");
}
