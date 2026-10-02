/**
 * @file unidic_joins.cc
 * @brief UniDic's joining costs, reduced for the published corpus (spec 033;
 *        contracts/corpus-joins.md).
 */
#include "dicts/unidic_joins.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <numeric>
#include <string>
#include <vector>

#include "logger/log.hpp"
#include "metrics/profiler.hh"

namespace DictManagement::WordJoins
{
bool Matrix::load(const std::string &path)
{
    RECORD_CALL();
    costs.clear();
    rightContexts = leftContexts = 0;
    std::ifstream in(path, std::ios::binary);
    std::uint16_t header[2] = {0, 0};
    if (!in.read(reinterpret_cast<char *>(header), sizeof header))
    {
        return false;
    }
    const std::size_t count = static_cast<std::size_t>(header[0]) * header[1];
    std::vector<std::int16_t> read(count);
    if (count == 0 || !in.read(reinterpret_cast<char *>(read.data()), static_cast<std::streamsize>(count * 2)))
    {
        return false;
    }
    rightContexts = header[0];
    leftContexts = header[1];
    costs = std::move(read);
    return true;
}

void Tables::index()
{
    RECORD_CALL();
    keptRightAt.assign(rightGroup.size(), -1);
    keptLeftAt.assign(leftGroup.size(), -1);
    for (std::size_t i = 0; i < keptRight.size(); ++i)
    {
        if (keptRight[i] >= 0 && static_cast<std::size_t>(keptRight[i]) < keptRightAt.size())
        {
            keptRightAt[static_cast<std::size_t>(keptRight[i])] = static_cast<std::int32_t>(i);
        }
    }
    for (std::size_t i = 0; i < keptLeft.size(); ++i)
    {
        if (keptLeft[i] >= 0 && static_cast<std::size_t>(keptLeft[i]) < keptLeftAt.size())
        {
            keptLeftAt[static_cast<std::size_t>(keptLeft[i])] = static_cast<std::int32_t>(i);
        }
    }
}

std::int32_t Tables::cost(std::int32_t right, std::int32_t left) const
{
    if (right < 0 || left < 0 || static_cast<std::size_t>(right) >= rightGroup.size() ||
        static_cast<std::size_t>(left) >= leftGroup.size())
    {
        return 0;
    }
    const std::int32_t r = keptRightAt.empty() ? -1 : keptRightAt[static_cast<std::size_t>(right)];
    const std::int32_t l = keptLeftAt.empty() ? -1 : keptLeftAt[static_cast<std::size_t>(left)];
    if (r >= 0 && l >= 0)
    {
        return exactCosts[static_cast<std::size_t>(r) * keptLeft.size() + static_cast<std::size_t>(l)];
    }
    return groupCosts[static_cast<std::size_t>(rightGroup[static_cast<std::size_t>(right)]) *
                          static_cast<std::size_t>(leftGroups) +
                      static_cast<std::size_t>(leftGroup[static_cast<std::size_t>(left)])];
}

std::size_t Tables::bytes() const
{
    return (leftGroup.size() + rightGroup.size() + keptRight.size() + keptLeft.size() + keptRightAt.size() +
            keptLeftAt.size()) *
               sizeof(std::int32_t) +
           (groupCosts.size() + exactCosts.size()) * sizeof(std::int16_t);
}

namespace
{
/// Group ids by key: context 0 its own group, contexts no row carries one
/// group between them, the rest one group a distinct key.
std::vector<std::int32_t> groupsOf(const std::vector<std::string> &keys, std::int32_t &count)
{
    std::map<std::string, std::int32_t> byKey;
    std::vector<std::int32_t> group(keys.size(), 0);
    count = 1; // group 0: context 0
    const std::int32_t uncarried = -1;
    std::int32_t uncarriedGroup = uncarried;
    for (std::size_t id = 1; id < keys.size(); ++id)
    {
        if (keys[id].empty())
        {
            if (uncarriedGroup == uncarried)
            {
                uncarriedGroup = count++;
            }
            group[id] = uncarriedGroup;
            continue;
        }
        auto [it, fresh] = byKey.try_emplace(keys[id], count);
        if (fresh)
        {
            ++count;
        }
        group[id] = it->second;
    }
    return group;
}

/// The @p keep ids of @p use most used (ties to the lower id), ascending;
/// unused ids are not kept.
std::vector<std::int32_t> mostUsed(const std::vector<std::uint64_t> &use, std::size_t keep)
{
    std::vector<std::int32_t> ids(use.size());
    std::iota(ids.begin(), ids.end(), 0);
    std::stable_sort(ids.begin(), ids.end(), [&](std::int32_t a, std::int32_t b)
                     { return use[static_cast<std::size_t>(a)] > use[static_cast<std::size_t>(b)]; });
    std::vector<std::int32_t> kept;
    for (std::int32_t id : ids)
    {
        if (kept.size() >= keep || use[static_cast<std::size_t>(id)] == 0)
        {
            break;
        }
        kept.push_back(id);
    }
    std::sort(kept.begin(), kept.end());
    return kept;
}

void writeBlob(SQLite::Statement &stmt, int index, const void *data, std::size_t bytes)
{
    // An empty vector's data() may be null, which SQLite stores as NULL; an
    // empty table is a zero-length BLOB.
    static const char kNothing = 0;
    stmt.bind(index, bytes == 0 ? static_cast<const void *>(&kNothing) : data, static_cast<int>(bytes));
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

Tables derive(const Matrix &full, const std::vector<std::string> &leftKey, const std::vector<std::string> &rightKey,
              const std::vector<std::uint64_t> &leftUse, const std::vector<std::uint64_t> &rightUse, std::size_t keep)
{
    RECORD_CALL();
    Tables t;
    std::vector<std::string> lkeys = leftKey, rkeys = rightKey;
    lkeys.resize(full.leftContexts);
    rkeys.resize(full.rightContexts);
    t.leftGroup = groupsOf(lkeys, t.leftGroups);
    t.rightGroup = groupsOf(rkeys, t.rightGroups);

    // The mean of each pair of groups' member costs, in one pass.
    const std::size_t gl = static_cast<std::size_t>(t.leftGroups), gr = static_cast<std::size_t>(t.rightGroups);
    std::vector<double> sum(gr * gl, 0.0);
    std::vector<std::uint64_t> members(gr * gl, 0);
    for (std::size_t left = 0; left < full.leftContexts; ++left)
    {
        const std::size_t lg = static_cast<std::size_t>(t.leftGroup[left]);
        const std::int16_t *row = full.costs.data() + left * full.rightContexts;
        for (std::size_t right = 0; right < full.rightContexts; ++right)
        {
            const std::size_t cell = static_cast<std::size_t>(t.rightGroup[right]) * gl + lg;
            sum[cell] += row[right];
            ++members[cell];
        }
    }
    t.groupCosts.resize(gr * gl);
    for (std::size_t cell = 0; cell < sum.size(); ++cell)
    {
        const double mean = members[cell] ? sum[cell] / static_cast<double>(members[cell]) : 0.0;
        t.groupCosts[cell] = static_cast<std::int16_t>(std::clamp(std::lround(mean), -32768L, 32767L));
    }

    std::vector<std::uint64_t> luse = leftUse, ruse = rightUse;
    luse.resize(full.leftContexts);
    ruse.resize(full.rightContexts);
    t.keptLeft = mostUsed(luse, keep);
    t.keptRight = mostUsed(ruse, keep);
    t.exactCosts.resize(t.keptRight.size() * t.keptLeft.size());
    for (std::size_t r = 0; r < t.keptRight.size(); ++r)
    {
        for (std::size_t l = 0; l < t.keptLeft.size(); ++l)
        {
            t.exactCosts[r * t.keptLeft.size() + l] =
                full.at(static_cast<std::size_t>(t.keptRight[r]), static_cast<std::size_t>(t.keptLeft[l]));
        }
    }
    t.index();
    return t;
}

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
        for (int side = 0; side < 2; ++side)
        {
            const std::vector<std::int32_t> &groups = side == 0 ? t.leftGroup : t.rightGroup;
            for (std::size_t id = 0; id < groups.size(); ++id)
            {
                group.bind(1, side);
                group.bind(2, static_cast<int>(id));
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
            const int id = groups.getColumn(1).getInt();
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
