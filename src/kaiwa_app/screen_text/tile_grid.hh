/// @file tile_grid.hh
/// @brief Which parts of the monitor changed, confirmed by comparing pixels
/// (spec 067, data-model TileGrid, research R1/R4).
///
/// The system's damage report only says where to look: GNOME reports the
/// whole screen and macOS never reports nothing. Every tile inside the
/// report is compared with what it held before, so what comes out is what
/// really changed.
#pragma once

#include "screen_text/rect_ops.hh"

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

namespace Kaiwa::ScreenText
{

/// Tile edge in desktop units [H].
constexpr int32_t kTile = 32;

/// Frames of history kept per tile: 3 s at 10 frames a second [H].
constexpr int32_t kHistoryFrames = 30;

/// A pixel counts as unchanged when no channel moved by more than this: a
/// compressed video's caption is not bit for bit the same from frame to frame [H].
constexpr int32_t kStillTolerance = 3;

/// A tile is "still" in a frame when at least this share of its pixels are
/// unchanged: the glyphs and outline of a caption over a moving picture [H].
constexpr double kStillShare = 0.25;

class TileGrid
{
  public:
    using Clock = std::chrono::steady_clock;

    /// Compares @p image with the previous one and returns the indices of the
    /// tiles that changed, in ascending order. @p damage is the system's
    /// report; nullopt compares everything. A change of size, scale or origin
    /// resets the grid and reports every tile that is not masked.
    std::vector<int32_t> update(const Platform::Image &image, const std::optional<std::vector<Rect>> &damage,
                                Clock::time_point now);

    /// Tiles under KaiwaLens's own windows (and Watch's band) are never
    /// compared or reported.
    void setMasked(const std::vector<Rect> &areas);

    /// Lens Mode's marks, where the screen stream cannot leave its window out
    /// (X11, XWayland: spec 068 R2): pixels inside @p areas (desktop units)
    /// are never compared, so the lens appearing, changing or going is not a
    /// change of the page. The areas painted before stay ignored for a few
    /// frames, while the compositor catches up.
    void setPainted(const std::vector<Rect> &areas);

    int32_t columns() const
    {
        return m_columns;
    }
    int32_t rows() const
    {
        return m_rows;
    }
    int32_t tileCount() const
    {
        return m_columns * m_rows;
    }

    /// The tile's rectangle in desktop units, clipped to the monitor.
    Rect tileRect(int32_t index) const;

    /// The tiles @p area touches.
    std::vector<int32_t> tilesIn(const Rect &area) const;

    bool masked(int32_t index) const;
    std::optional<Clock::time_point> changedAt(int32_t index) const;

    /// One bit per frame, bit 0 the newest; a set bit is a frame in which the
    /// tile changed.
    uint32_t history(int32_t index) const;

    /// Frames among the last kHistoryFrames in which the tile changed.
    int32_t changesInWindow(int32_t index) const;

    /// Consecutive frames in which the tile was still (kStillShare of its
    /// pixels unchanged), counting the frames the system reported nothing in.
    int32_t stillRun(int32_t index) const;

    /// The frame number at which the tile's current still run began; a new
    /// value is a new run, so a caption that changed is told from one that did not.
    int32_t stillRunStart(int32_t index) const;

    /// Frames compared since the grid was made or reset, so the history can be
    /// judged by the frames it covers.
    int32_t framesSeen() const
    {
        return m_framesSeen;
    }

    Rect monitor() const
    {
        return m_monitor;
    }

  private:
    void reset(const Platform::Image &image);
    int32_t pixelTile() const;

    Rect m_monitor;
    float m_scale = 0.0f;
    int32_t m_columns = 0;
    int32_t m_rows = 0;
    int32_t m_framesSeen = 0;
    int32_t m_width = 0; ///< image size in pixels
    int32_t m_height = 0;
    std::vector<std::uint8_t> m_previous;
    std::vector<std::optional<Clock::time_point>> m_changedAt;
    std::vector<uint32_t> m_history;
    std::vector<int32_t> m_stillRun;
    std::vector<int32_t> m_stillStart;
    std::vector<bool> m_masked;
    std::vector<bool> m_uncovered; ///< masked until now: compared next frame, reported or not
    std::vector<Rect> m_maskAreas;
    std::vector<Rect> m_painted;       ///< the lens's marks now
    std::vector<Rect> m_paintedBefore; ///< the marks it showed before
    int32_t m_paintedBeforeFrames = 0; ///< frames left to ignore m_paintedBefore
};

} // namespace Kaiwa::ScreenText
