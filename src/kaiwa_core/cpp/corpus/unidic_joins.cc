/**
 * @file unidic_joins.cc
 * @brief UniDic's joining costs, reduced for the published corpus (spec 033;
 *        contracts/corpus-joins.md).
 */
#include "dicts/unidic_joins.hh"

#include <cstdint>
#include <SQLiteCpp/SQLiteCpp.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "logger/log.hpp"
#include "metrics/profiler.hh"

namespace DictManagement::WordJoins
{
namespace
{
void writeBlob(SQLite::Statement &stmt, int32_t index, const void *data, std::size_t bytes)
{
    // An empty vector's data() may be null, which SQLite stores as NULL; an
    // empty table is a zero-length BLOB.
    static const char kNothing = 0;
    stmt.bind(index, bytes == 0 ? static_cast<const void *>(&kNothing) : data, static_cast<int32_t>(bytes));
}

template <typename T> std::vector<T> readBlob(const SQLite::Column &column)
{
    std::vector<T> out(static_cast<std::size_t>(column.getBytes()) / sizeof(T));
    if (!out.empty())
    {
        std::memcpy(out.data(), column.getBlob(), out.size() * sizeof(T));
    }
    return out;
}
} // namespace

bool write(SQLite::Database &db, const Tables &t)
{
    RECORD_CALL();
    try
    {
        SQLite::Transaction transaction(db);
        db.exec("DROP TABLE IF EXISTS UniDicContextGroup;");
        db.exec("DROP TABLE IF EXISTS UniDicGroupCost;");
        db.exec("DROP TABLE IF EXISTS UniDicExactCost;");
        db.exec("CREATE TABLE UniDicContextGroup(side INTEGER NOT NULL, context_id INTEGER NOT NULL, "
                "group_id INTEGER NOT NULL, PRIMARY KEY(side, context_id));");
        db.exec("CREATE TABLE UniDicGroupCost(right_groups INTEGER NOT NULL, left_groups INTEGER NOT NULL, "
                "costs BLOB NOT NULL);");
        db.exec("CREATE TABLE UniDicExactCost(right_ids BLOB NOT NULL, left_ids BLOB NOT NULL, costs BLOB NOT NULL);");
        SQLite::Statement group(db, "INSERT INTO UniDicContextGroup(side, context_id, group_id) VALUES (?, ?, ?);");
        for (int32_t side = 0; side < 2; ++side)
        {
            const std::vector<std::int32_t> &groups = side == 0 ? t.leftGroup : t.rightGroup;
            for (std::size_t id = 0; id < groups.size(); ++id)
            {
                group.bind(1, side);
                group.bind(2, static_cast<int32_t>(id));
                group.bind(3, groups[id]);
                group.exec();
                group.reset();
            }
        }
        SQLite::Statement costs(db, "INSERT INTO UniDicGroupCost(right_groups, left_groups, costs) VALUES (?, ?, ?);");
        costs.bind(1, t.rightGroups);
        costs.bind(2, t.leftGroups);
        writeBlob(costs, 3, t.groupCosts.data(), t.groupCosts.size() * sizeof(std::int16_t));
        costs.exec();
        SQLite::Statement exact(db, "INSERT INTO UniDicExactCost(right_ids, left_ids, costs) VALUES (?, ?, ?);");
        writeBlob(exact, 1, t.keptRight.data(), t.keptRight.size() * sizeof(std::int32_t));
        writeBlob(exact, 2, t.keptLeft.data(), t.keptLeft.size() * sizeof(std::int32_t));
        writeBlob(exact, 3, t.exactCosts.data(), t.exactCosts.size() * sizeof(std::int16_t));
        exact.exec();
        transaction.commit();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("WordJoins::write", e);
        return false;
    }
}

bool read(SQLite::Database &db, Tables &t, std::string &why)
{
    RECORD_CALL();
    t = Tables{};
    try
    {
        if (!db.tableExists("UniDicContextGroup") || !db.tableExists("UniDicGroupCost") ||
            !db.tableExists("UniDicExactCost"))
        {
            why = "the corpus has no joining tables";
            return false;
        }
        SQLite::Statement groups(db, "SELECT side, context_id, group_id FROM UniDicContextGroup;");
        while (groups.executeStep())
        {
            std::vector<std::int32_t> &side = groups.getColumn(0).getInt() == 0 ? t.leftGroup : t.rightGroup;
            const int32_t id = groups.getColumn(1).getInt();
            if (id < 0)
            {
                continue;
            }
            if (side.size() <= static_cast<std::size_t>(id))
            {
                side.resize(static_cast<std::size_t>(id) + 1, 0);
            }
            side[static_cast<std::size_t>(id)] = groups.getColumn(2).getInt();
        }
        SQLite::Statement costs(db, "SELECT right_groups, left_groups, costs FROM UniDicGroupCost LIMIT 1;");
        if (costs.executeStep())
        {
            t.rightGroups = costs.getColumn(0).getInt();
            t.leftGroups = costs.getColumn(1).getInt();
            t.groupCosts = readBlob<std::int16_t>(costs.getColumn(2));
        }
        SQLite::Statement exact(db, "SELECT right_ids, left_ids, costs FROM UniDicExactCost LIMIT 1;");
        if (exact.executeStep())
        {
            t.keptRight = readBlob<std::int32_t>(exact.getColumn(0));
            t.keptLeft = readBlob<std::int32_t>(exact.getColumn(1));
            t.exactCosts = readBlob<std::int16_t>(exact.getColumn(2));
        }
    }
    catch (const SQLite::Exception &e)
    {
        why = std::string("the joining tables cannot be read: ") + e.what();
        t = Tables{};
        return false;
    }

    // The contract's checks: the shapes agree, and every group exists.
    const auto groupsFit = [](const std::vector<std::int32_t> &groups, std::int32_t count)
    { return std::all_of(groups.begin(), groups.end(), [&](std::int32_t g) { return g >= 0 && g < count; }); };
    if (t.leftGroup.empty() || t.rightGroup.empty())
    {
        why = "the joining tables group no contexts";
    }
    else if (t.groupCosts.size() != static_cast<std::size_t>(t.rightGroups) * static_cast<std::size_t>(t.leftGroups))
    {
        why = "the group costs are not right groups x left groups";
    }
    else if (!groupsFit(t.leftGroup, t.leftGroups) || !groupsFit(t.rightGroup, t.rightGroups))
    {
        why = "a context's group is outside the group costs";
    }
    else if (t.exactCosts.size() != t.keptRight.size() * t.keptLeft.size())
    {
        why = "the exact costs are not kept right x kept left";
    }
    else
    {
        why.clear();
        t.index();
        return true;
    }
    t = Tables{};
    return false;
}
} // namespace DictManagement::WordJoins
