/**
 * @file joins_tables.cc
 * @brief The joining tables' arithmetic (spec 033), in kaiwa_analyser:
 *        reading MeCab's matrix.bin, deriving the reduced tables, and the
 *        cost lookup the lattice asks on every step. Writing and reading
 *        them in the corpus is cpp/corpus/unidic_joins.cc's.
 */

#include "dicts/unidic_joins.hh"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <numeric>
#include <string>
#include <vector>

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
} // namespace DictManagement::WordJoins
