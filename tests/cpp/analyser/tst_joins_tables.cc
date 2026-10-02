/**
 * @file tst_joins_tables.cc
 * @brief The joining tables' arithmetic (spec 033 T007; contracts/
 *        corpus-joins.md), on a matrix small enough to check by hand. Their
 *        writing and reading in the corpus is tst_word_joins.cc's.
 */
#include <gtest/gtest.h>

#include "dicts/unidic_joins.hh"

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

TEST(WordJoinsTables, GroupsMeansAndExactCosts)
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
}
