/**
 * @file unidic_joins.hh
 * @brief UniDic's joining costs, reduced to fit the published corpus (spec 033).
 *
 * UniDic says how likely each word is to follow another through a table of
 * costs between contexts: a word's right context against the next word's
 * left context. In full it is about 15,600 by 15,400 costs, 481 MB, shipped
 * only in MeCab's dictionary. What the corpus carries instead (research R2,
 * contracts/corpus-joins.md):
 *
 *   - every context's group, contexts grouped by UniDic's part-of-speech and
 *     conjugation fields;
 *   - for each pair of groups, the mean of its members' costs;
 *   - the exact costs among the most-used contexts on each side.
 *
 * Measured on annotated Japanese sentences: within 0.04 points of the full table, in
 * about 5.8 MB. This file derives the tables, writes them and reads them
 * back; which contexts are most used is counted by the corpus build.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "kaiwa_api.hh"

namespace SQLite
{
class Database;
}

namespace DictManagement::WordJoins
{
/// UniDic's full table as MeCab ships it (matrix.bin): costs of a word with
/// right context `right` followed by one with left context `left`.
struct KAIWA_API Matrix
{
    std::size_t rightContexts = 0; ///< matrix.bin's first header field
    std::size_t leftContexts = 0;  ///< its second
    std::vector<std::int16_t> costs;

    std::int16_t at(std::size_t right, std::size_t left) const
    {
        return costs[left * rightContexts + right];
    }
    /// Read a matrix.bin; false (and empty) when it is not one.
    bool load(const std::string &path);
};

/// The three tables of contracts/corpus-joins.md, in memory.
struct KAIWA_API Tables
{
    std::vector<std::int32_t> leftGroup;  ///< by left context id
    std::vector<std::int32_t> rightGroup; ///< by right context id
    std::int32_t leftGroups = 0;
    std::int32_t rightGroups = 0;
    std::vector<std::int16_t> groupCosts; ///< rightGroups x leftGroups, row-major
    std::vector<std::int32_t> keptRight;  ///< ascending
    std::vector<std::int32_t> keptLeft;   ///< ascending
    std::vector<std::int16_t> exactCosts; ///< keptRight x keptLeft, row-major

    /// Index of each kept id in keptRight/keptLeft, or -1; filled by index().
    std::vector<std::int32_t> keptRightAt;
    std::vector<std::int32_t> keptLeftAt;

    bool empty() const
    {
        return groupCosts.empty();
    }
    /// Fill keptRightAt and keptLeftAt; call after the vectors are set.
    void index();
    /// The joining cost of right context @p right followed by left context
    /// @p left: exact where both are kept, else the groups' cost. 0 for an
    /// id outside the tables.
    std::int32_t cost(std::int32_t right, std::int32_t left) const;
    /// Bytes the tables take in memory.
    std::size_t bytes() const;
};

/// Derive the tables from @p full. @p leftKey and @p rightKey give each
/// context id its grouping key (empty: no row carries it); @p leftUse and
/// @p rightUse how often each was used; @p keep how many of the most used
/// to keep exactly, each side. Context 0, the beginning and end of text, is
/// a group of its own on each side.
KAIWA_API Tables derive(const Matrix &full, const std::vector<std::string> &leftKey,
                        const std::vector<std::string> &rightKey, const std::vector<std::uint64_t> &leftUse,
                        const std::vector<std::uint64_t> &rightUse, std::size_t keep);

/// Replace the three tables in @p db with @p tables. False on an SQL error.
KAIWA_API bool write(SQLite::Database &db, const Tables &tables);

/// Read the tables from @p db, checked against the contract; false (and
/// @p tables empty) when they are absent or do not fit together, with the
/// reason in @p why.
KAIWA_API bool read(SQLite::Database &db, Tables &tables, std::string &why);
} // namespace DictManagement::WordJoins
