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

TEST(UniDictCompilerTest, JoiningTablesFromAMatrix)
{
    const WJ::Matrix m = sample();
    ASSERT_EQ(m.at(2, 3), 23);

    // Left contexts 1 and 2 share a key, 3 has its own; rights 1 and 2 share.
    const std::vector<std::string> leftKey = {"", "verb", "verb", "noun"};
    const std::vector<std::string> rightKey = {"", "noun", "noun"};
    // Only left 3 and right 2 are used enough to keep, one each.
    const std::vector<std::uint64_t> leftUse = {0, 1, 0, 9};
    const std::vector<std::uint64_t> rightUse = {0, 0, 5};
    const WJ::Tables t = WJ::derive(m, leftKey, rightKey, leftUse, rightUse, 1);

    // Context 0 is its own group; the keys make the rest.
    EXPECT_EQ(t.leftGroups, 3);
    EXPECT_EQ(t.rightGroups, 2);
    EXPECT_EQ(t.leftGroup[1], t.leftGroup[2]);
    EXPECT_NE(t.leftGroup[1], t.leftGroup[3]);
    EXPECT_NE(t.leftGroup[0], t.leftGroup[1]);
    EXPECT_EQ(t.rightGroup[1], t.rightGroup[2]);

    // A group cost is its members' mean: rights {1,2} x lefts {1,2} =
    // (11 + 12 + 21 + 22) / 4 = 16.5, rounded to 17.
    EXPECT_EQ(t.cost(1, 1), 17);
    EXPECT_EQ(t.cost(1, 2), 17);
    // The kept pair is exact: right 2 followed by left 3 = 23 (the group
    // mean of rights {1,2} x left {3} would be 18).
    ASSERT_EQ(t.keptRight, std::vector<std::int32_t>({2}));
    ASSERT_EQ(t.keptLeft, std::vector<std::int32_t>({3}));
    EXPECT_EQ(t.cost(2, 3), 23);
    EXPECT_EQ(t.cost(1, 3), 18);
    // Context 0, the beginning and end of text: its own group's costs.
    EXPECT_EQ(t.cost(0, 0), 0);
    EXPECT_EQ(t.cost(2, 0), 15); // rights {1,2} x left {0} = (10 + 20) / 2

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
