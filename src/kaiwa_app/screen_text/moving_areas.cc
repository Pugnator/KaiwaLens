/// @file moving_areas.cc
/// @brief Spec 067 US3, research R5.

#include "screen_text/moving_areas.hh"

#include <algorithm>
#include <queue>

namespace Kaiwa::ScreenText
{

namespace
{
/// Connected groups (4-neighbour) of the tiles for which @p in is true.
template <typename Pred>
std::vector<std::vector<int32_t>> groups(const TileGrid &grid, Pred in)
{
    std::vector<std::vector<int32_t>> out;
    std::vector<bool> seen(static_cast<std::size_t>(grid.tileCount()), false);
    for (int32_t start = 0; start < grid.tileCount(); ++start)
    {
        if (seen[static_cast<std::size_t>(start)] || !in(start))
        {
            continue;
        }
        std::vector<int32_t> group;
        std::queue<int32_t> todo;
        todo.push(start);
        seen[static_cast<std::size_t>(start)] = true;
        while (!todo.empty())
        {
            const int32_t t = todo.front();
            todo.pop();
            group.push_back(t);
            const int32_t col = t % grid.columns();
            const int32_t row = t / grid.columns();
            const int32_t next[4] = {col > 0 ? t - 1 : -1, col + 1 < grid.columns() ? t + 1 : -1,
                                     row > 0 ? t - grid.columns() : -1, row + 1 < grid.rows() ? t + grid.columns() : -1};
            for (int32_t n : next)
            {
                if (n >= 0 && !seen[static_cast<std::size_t>(n)] && in(n))
                {
                    seen[static_cast<std::size_t>(n)] = true;
                    todo.push(n);
                }
            }
        }
        out.push_back(std::move(group));
    }
    return out;
}

Rect boundsOf(const TileGrid &grid, const std::vector<int32_t> &tiles)
{
    Rect r;
    for (int32_t t : tiles)
    {
        r = unite(r, grid.tileRect(t));
    }
    return r;
}
} // namespace

void MovingAreas::clear()
{
    m_areas.clear();
    m_moving.clear();
    m_overlayReadAt.clear();
    m_runHandedOut.clear();
    m_handedAtFrame.clear();
    m_recent.clear();
    m_tiles = 0;
}

bool MovingAreas::moving(int32_t tile) const
{
    return tile >= 0 && tile < static_cast<int32_t>(m_moving.size()) && m_moving[static_cast<std::size_t>(tile)];
}

MovingAreas::Change MovingAreas::update(const TileGrid &grid, Clock::time_point now)
{
    Change change;
    if (grid.tileCount() != m_tiles)
    {
        clear();
        m_tiles = grid.tileCount();
        m_moving.assign(static_cast<std::size_t>(m_tiles), false);
        m_overlayReadAt.assign(static_cast<std::size_t>(m_tiles), Clock::time_point{});
        m_runHandedOut.assign(static_cast<std::size_t>(m_tiles), -1);
        m_handedAtFrame.assign(static_cast<std::size_t>(m_tiles), -kOverlayReissueFrames);
    }
    if (m_tiles == 0)
    {
        return change;
    }

    // 1. A moving picture stops: nothing in it has changed for a while.
    for (std::size_t i = 0; i < m_areas.size();)
    {
        bool active = false;
        for (int32_t t : m_areas[i].tiles)
        {
            const auto at = grid.changedAt(t);
            if (at.has_value() && now - *at < kPausedAfter)
            {
                active = true;
                break;
            }
        }
        if (active)
        {
            ++i;
            continue;
        }
        change.stopped.push_back(m_areas[i].bounds);
        for (int32_t t : m_areas[i].tiles)
        {
            m_moving[static_cast<std::size_t>(t)] = false;
        }
        m_areas.erase(m_areas.begin() + static_cast<std::ptrdiff_t>(i));
    }

    // 2. New moving pictures: tiles that changed in most of the frames seen.
    const int32_t seen = std::min(grid.framesSeen(), kHistoryFrames);
    if (seen >= kMovingMinFrames)
    {
        const double needed = kMovingShare * static_cast<double>(seen);
        // A tile that has not changed lately is not moving, whatever its history
        // says: a paused picture sends no frames to age it.
        auto candidate = [&](int32_t t)
        {
            const auto at = grid.changedAt(t);
            return !grid.masked(t) && at.has_value() && now - *at < kPausedAfter &&
                   static_cast<double>(grid.changesInWindow(t)) >= needed;
        };
        for (auto &group : groups(grid, candidate))
        {
            const Rect bounds = boundsOf(grid, group);
            if (bounds.width < kMovingMinWidth || bounds.height < kMovingMinHeight)
            {
                continue;
            }
            // The same picture as one already known grows it; else a new one.
            Area *known = nullptr;
            for (Area &a : m_areas)
            {
                if (intersects(a.bounds, bounds))
                {
                    known = &a;
                    break;
                }
            }
            if (known != nullptr)
            {
                for (int32_t t : group)
                {
                    if (!m_moving[static_cast<std::size_t>(t)])
                    {
                        m_moving[static_cast<std::size_t>(t)] = true;
                        known->tiles.push_back(t);
                    }
                }
                known->bounds = unite(known->bounds, bounds);
                continue;
            }
            Area area;
            area.bounds = bounds;
            area.tiles = group;
            area.since = now;
            for (int32_t t : group)
            {
                m_moving[static_cast<std::size_t>(t)] = true;
            }
            change.started.push_back(bounds);
            m_areas.push_back(std::move(area));
        }
    }

    // 3. Still overlays: inside a moving area but not moving themselves, and
    // unchanged for a moment since they last changed. Handed out once per
    // change: the tile has to change again to be read again.
    for (const Area &area : m_areas)
    {
        auto overlay = [&](int32_t t)
        {
            if (grid.masked(t) || !intersects(grid.tileRect(t), area.bounds))
            {
                return false;
            }
            const auto at = grid.changedAt(t);
            if (m_moving[static_cast<std::size_t>(t)])
            {
                // A caption over the picture: the tile changes, but its own
                // pixels hold still, and the same run is handed out once.
                return grid.stillRun(t) >= kOverlayFrames &&
                       m_runHandedOut[static_cast<std::size_t>(t)] != grid.stillRunStart(t) &&
                       grid.framesSeen() - m_handedAtFrame[static_cast<std::size_t>(t)] >= kOverlayReissueFrames;
            }
            // An opaque caption or a HUD: the tile does not change at all.
            return at.has_value() && now - *at >= kOverlayStill && m_overlayReadAt[static_cast<std::size_t>(t)] < *at;
        };
        // The tiles that qualify, joined across the gaps between glyphs into
        // lines; each line is one group, bounded by the tiles that qualified.
        std::vector<bool> qualifies(static_cast<std::size_t>(grid.tileCount()), false);
        std::vector<bool> near(static_cast<std::size_t>(grid.tileCount()), false);
        for (int32_t t = 0; t < grid.tileCount(); ++t)
        {
            if (!overlay(t))
            {
                continue;
            }
            qualifies[static_cast<std::size_t>(t)] = true;
            const int32_t col = t % grid.columns();
            const int32_t row = t / grid.columns();
            for (int32_t r = std::max(0, row - kOverlayJoinRows); r <= std::min(grid.rows() - 1, row + kOverlayJoinRows); ++r)
            {
                for (int32_t c = std::max(0, col - kOverlayJoinColumns);
                     c <= std::min(grid.columns() - 1, col + kOverlayJoinColumns); ++c)
                {
                    near[static_cast<std::size_t>(r * grid.columns() + c)] = true;
                }
            }
        }
        for (auto &joined : groups(grid, [&](int32_t t) { return near[static_cast<std::size_t>(t)]; }))
        {
            std::vector<int32_t> group;
            for (int32_t t : joined)
            {
                if (qualifies[static_cast<std::size_t>(t)])
                {
                    group.push_back(t);
                }
            }
            if (group.empty())
            {
                continue;
            }
            const Rect rect = boundsOf(grid, group);
            auto spokenFor = [&]
            {
                for (int32_t t : group)
                {
                    m_overlayReadAt[static_cast<std::size_t>(t)] = now;
                    m_runHandedOut[static_cast<std::size_t>(t)] = grid.stillRunStart(t);
                }
            };
            if (rect.height > kOverlayMaxHeight)
            {
                spokenFor(); // a panel of the picture: not offered again until its run changes
                continue;
            }
            // The same caption, seen through slightly different tiles each
            // frame, is one caption: not again within the gap.
            const int32_t frame = grid.framesSeen();
            const bool again = std::any_of(m_recent.begin(), m_recent.end(),
                                           [&](const Handed &h)
                                           {
                                               // Already read: this line lies inside one handed out lately. A
                                               // line that grew past it (the caption filling in) is new.
                                               return frame - h.frame < kOverlaySameFrames && contains(grow(h.rect, kTile / 2), rect);
                                           });
            if (again)
            {
                continue; // offered again next frame, until the gap has passed
            }
            spokenFor();
            for (int32_t t : group)
            {
                m_handedAtFrame[static_cast<std::size_t>(t)] = frame;
            }
            m_recent.push_back({rect, frame});
            change.overlays.push_back(rect);
        }
        std::erase_if(m_recent, [&](const Handed &h) { return grid.framesSeen() - h.frame > 3 * kOverlaySameFrames; });
    }
    return change;
}

} // namespace Kaiwa::ScreenText
