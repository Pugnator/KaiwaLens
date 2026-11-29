/// @file tile_grid.cc
/// @brief Spec 067, data-model TileGrid.

#include "screen_text/tile_grid.hh"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace Kaiwa::ScreenText
{

namespace
{
constexpr uint32_t kHistoryMask = (kHistoryFrames >= 32) ? 0xFFFFFFFFu : ((1u << kHistoryFrames) - 1u);
constexpr int32_t kBytesPerPixel = 4;
/// Frames the marks the lens showed before stay ignored: the compositor may
/// still show them in the next frame or two [H].
constexpr int32_t kPaintedLinger = 5;

/// A rectangle in the frame's pixels, inclusive-exclusive.
struct PixelRect
{
    int32_t x0, y0, x1, y1;
};
} // namespace

int32_t TileGrid::pixelTile() const
{
    return std::max(1, static_cast<int32_t>(std::lround(static_cast<double>(kTile) * m_scale)));
}

void TileGrid::reset(const Platform::Image &image)
{
    m_monitor = Rect{image.originX, image.originY, static_cast<int32_t>(std::lround(image.width / image.scale)),
                     static_cast<int32_t>(std::lround(image.height / image.scale))};
    m_scale = image.scale;
    m_width = image.width;
    m_height = image.height;
    m_columns = (m_monitor.width + kTile - 1) / kTile;
    m_rows = (m_monitor.height + kTile - 1) / kTile;
    m_previous.assign(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(image.height), 0);
    m_changedAt.assign(static_cast<std::size_t>(tileCount()), std::nullopt);
    m_history.assign(static_cast<std::size_t>(tileCount()), 0u);
    m_stillRun.assign(static_cast<std::size_t>(tileCount()), 0);
    m_stillStart.assign(static_cast<std::size_t>(tileCount()), 0);
    m_masked.assign(static_cast<std::size_t>(tileCount()), false);
    m_uncovered.assign(static_cast<std::size_t>(tileCount()), false);
    m_framesSeen = 0;
    setMasked(m_maskAreas);
}

void TileGrid::setPainted(const std::vector<Rect> &areas)
{
    if (areas == m_painted)
    {
        return;
    }
    if (!m_painted.empty())
    {
        m_paintedBefore = m_painted;
        m_paintedBeforeFrames = kPaintedLinger;
    }
    m_painted = areas;
}

void TileGrid::setMasked(const std::vector<Rect> &areas)
{
    m_maskAreas = areas;
    const std::vector<bool> before = m_masked;
    std::fill(m_masked.begin(), m_masked.end(), false);
    for (const Rect &area : areas)
    {
        for (int32_t index : tilesIn(area))
        {
            m_masked[static_cast<std::size_t>(index)] = true;
        }
    }
    // A window of ours that went away uncovered what the system already
    // reported changing while it was masked: a closed card's page came back
    // in a frame its mask hid, and no report would name it again, so the lines
    // under it stayed stale for good (found 2026-11-29, decision log 026).
    m_uncovered.resize(m_masked.size(), false);
    for (std::size_t i = 0; i < m_masked.size() && i < before.size(); ++i)
    {
        if (before[i] && !m_masked[i])
        {
            m_uncovered[i] = true;
        }
    }
}

Rect TileGrid::tileRect(int32_t index) const
{
    const int32_t col = index % m_columns;
    const int32_t row = index / m_columns;
    const Rect tile{m_monitor.x + col * kTile, m_monitor.y + row * kTile, kTile, kTile};
    return clip(tile, m_monitor);
}

std::vector<int32_t> TileGrid::tilesIn(const Rect &area) const
{
    std::vector<int32_t> tiles;
    const Rect inside = clip(area, m_monitor);
    if (inside.empty() || m_columns == 0)
    {
        return tiles;
    }
    const int32_t c0 = (inside.x - m_monitor.x) / kTile;
    const int32_t c1 = (right(inside) - 1 - m_monitor.x) / kTile;
    const int32_t r0 = (inside.y - m_monitor.y) / kTile;
    const int32_t r1 = (bottom(inside) - 1 - m_monitor.y) / kTile;
    for (int32_t r = r0; r <= r1 && r < m_rows; ++r)
    {
        for (int32_t c = c0; c <= c1 && c < m_columns; ++c)
        {
            tiles.push_back(r * m_columns + c);
        }
    }
    return tiles;
}

bool TileGrid::masked(int32_t index) const
{
    return index >= 0 && index < tileCount() && m_masked[static_cast<std::size_t>(index)];
}

std::optional<TileGrid::Clock::time_point> TileGrid::changedAt(int32_t index) const
{
    return (index >= 0 && index < tileCount()) ? m_changedAt[static_cast<std::size_t>(index)] : std::nullopt;
}

uint32_t TileGrid::history(int32_t index) const
{
    return (index >= 0 && index < tileCount()) ? m_history[static_cast<std::size_t>(index)] : 0u;
}

int32_t TileGrid::stillRun(int32_t index) const
{
    return (index >= 0 && index < tileCount()) ? m_stillRun[static_cast<std::size_t>(index)] : 0;
}

int32_t TileGrid::stillRunStart(int32_t index) const
{
    return (index >= 0 && index < tileCount()) ? m_stillStart[static_cast<std::size_t>(index)] : 0;
}

int32_t TileGrid::changesInWindow(int32_t index) const
{
    uint32_t bits = history(index) & kHistoryMask;
    int32_t n = 0;
    while (bits != 0)
    {
        n += static_cast<int32_t>(bits & 1u);
        bits >>= 1;
    }
    return n;
}

std::vector<int32_t> TileGrid::update(const Platform::Image &image, const std::optional<std::vector<Rect>> &damage,
                                      Clock::time_point now)
{
    std::vector<int32_t> changed;
    if (image.empty() || image.scale <= 0.0f)
    {
        return changed;
    }
    const bool sameShape = !m_previous.empty() && image.width == m_width && image.height == m_height &&
                           image.scale == m_scale && image.originX == m_monitor.x && image.originY == m_monitor.y;
    const bool fresh = !sameShape;
    if (fresh)
    {
        reset(image);
    }

    // The tiles to look at: all of them on a reset or without a report.
    std::vector<int32_t> candidates;
    if (fresh || !damage.has_value())
    {
        candidates.resize(static_cast<std::size_t>(tileCount()));
        for (int32_t i = 0; i < tileCount(); ++i)
        {
            candidates[static_cast<std::size_t>(i)] = i;
        }
    }
    else
    {
        std::vector<bool> seen(static_cast<std::size_t>(tileCount()), false);
        for (const Rect &r : *damage)
        {
            for (int32_t index : tilesIn(r))
            {
                if (!seen[static_cast<std::size_t>(index)])
                {
                    seen[static_cast<std::size_t>(index)] = true;
                    candidates.push_back(index);
                }
            }
        }
        for (int32_t i = 0; i < tileCount(); ++i)
        {
            if (m_uncovered[static_cast<std::size_t>(i)] && !seen[static_cast<std::size_t>(i)])
            {
                candidates.push_back(i);
            }
        }
        std::sort(candidates.begin(), candidates.end());
    }
    for (int32_t index : candidates)
    {
        if (!m_masked[static_cast<std::size_t>(index)])
        {
            m_uncovered[static_cast<std::size_t>(index)] = false; // compared now
        }
    }

    for (uint32_t &h : m_history)
    {
        h = (h << 1) & kHistoryMask;
    }
    ++m_framesSeen;
    // Every tile is taken to be still this frame unless the comparison below says
    // otherwise; a tile no report named is, by the system's word.
    for (int32_t i = 0; i < tileCount(); ++i)
    {
        ++m_stillRun[static_cast<std::size_t>(i)];
    }

    // The lens's marks in this frame's pixels, now and just before (R2).
    std::vector<PixelRect> painted;
    const auto addPainted = [&](const std::vector<Rect> &areas)
    {
        for (const Rect &r : areas)
        {
            const PixelRect p{
                std::max(0, static_cast<int32_t>(std::floor((r.x - m_monitor.x) * m_scale)) - 1),
                std::max(0, static_cast<int32_t>(std::floor((r.y - m_monitor.y) * m_scale)) - 1),
                std::min(m_width, static_cast<int32_t>(std::ceil((r.x + r.width - m_monitor.x) * m_scale)) + 1),
                std::min(m_height, static_cast<int32_t>(std::ceil((r.y + r.height - m_monitor.y) * m_scale)) + 1)};
            if (p.x1 > p.x0 && p.y1 > p.y0)
            {
                painted.push_back(p);
            }
        }
    };
    addPainted(m_painted);
    if (m_paintedBeforeFrames > 0)
    {
        addPainted(m_paintedBefore);
        --m_paintedBeforeFrames;
    }

    const int32_t tilePx = pixelTile();
    std::vector<PixelRect> paintedHere;
    for (int32_t index : candidates)
    {
        if (m_masked[static_cast<std::size_t>(index)])
        {
            continue;
        }
        const int32_t col = index % m_columns;
        const int32_t row = index / m_columns;
        const int32_t x0 = col * tilePx;
        const int32_t y0 = row * tilePx;
        const int32_t x1 = std::min(x0 + tilePx, m_width);
        const int32_t y1 = std::min(y0 + tilePx, m_height);
        if (x1 <= x0 || y1 <= y0)
        {
            continue;
        }
        paintedHere.clear();
        for (const PixelRect &p : painted)
        {
            if (p.x0 < x1 && x0 < p.x1 && p.y0 < y1 && y0 < p.y1)
            {
                paintedHere.push_back(p);
            }
        }
        const auto isPainted = [&](int32_t x, int32_t y)
        {
            for (const PixelRect &p : paintedHere)
            {
                if (x >= p.x0 && x < p.x1 && y >= p.y0 && y < p.y1)
                {
                    return true;
                }
            }
            return false;
        };
        const std::size_t rowBytes = static_cast<std::size_t>(x1 - x0) * kBytesPerPixel;
        bool differs = fresh;
        for (int32_t y = y0; y < y1 && !differs; ++y)
        {
            const std::size_t offset =
                static_cast<std::size_t>(y) * image.stride + static_cast<std::size_t>(x0) * kBytesPerPixel;
            if (paintedHere.empty())
            {
                differs = std::memcmp(image.pixels.data() + offset, m_previous.data() + offset, rowBytes) != 0;
                continue;
            }
            const std::uint8_t *now = image.pixels.data() + offset;
            const std::uint8_t *was = m_previous.data() + offset;
            for (int32_t x = x0; x < x1 && !differs; ++x, now += kBytesPerPixel, was += kBytesPerPixel)
            {
                differs = !isPainted(x, y) && std::memcmp(now, was, kBytesPerPixel) != 0;
            }
        }
        if (!differs)
        {
            continue;
        }
        // How much of it did not move? A caption's own pixels hold still
        // while the picture behind them changes (spec 067 R5).
        int64_t still = 0;
        int64_t total = 0;
        for (int32_t y = y0; y < y1; ++y)
        {
            const std::size_t offset =
                static_cast<std::size_t>(y) * image.stride + static_cast<std::size_t>(x0) * kBytesPerPixel;
            const std::uint8_t *now = image.pixels.data() + offset;
            const std::uint8_t *was = m_previous.data() + offset;
            for (int32_t x = 0; x < x1 - x0; ++x, now += kBytesPerPixel, was += kBytesPerPixel)
            {
                if (!paintedHere.empty() && isPainted(x0 + x, y))
                {
                    continue;
                }
                ++total;
                const int32_t d0 = std::abs(static_cast<int32_t>(now[0]) - was[0]);
                const int32_t d1 = std::abs(static_cast<int32_t>(now[1]) - was[1]);
                const int32_t d2 = std::abs(static_cast<int32_t>(now[2]) - was[2]);
                still += (d0 <= kStillTolerance && d1 <= kStillTolerance && d2 <= kStillTolerance) ? 1 : 0;
            }
        }
        if (fresh || static_cast<double>(still) < kStillShare * static_cast<double>(total))
        {
            m_stillRun[static_cast<std::size_t>(index)] = 0;
            m_stillStart[static_cast<std::size_t>(index)] = m_framesSeen;
        }
        for (int32_t y = y0; y < y1; ++y)
        {
            const std::size_t offset =
                static_cast<std::size_t>(y) * image.stride + static_cast<std::size_t>(x0) * kBytesPerPixel;
            std::memcpy(m_previous.data() + offset, image.pixels.data() + offset, rowBytes);
        }
        m_changedAt[static_cast<std::size_t>(index)] = now;
        m_history[static_cast<std::size_t>(index)] |= 1u;
        changed.push_back(index);
    }
    return changed;
}

} // namespace Kaiwa::ScreenText
