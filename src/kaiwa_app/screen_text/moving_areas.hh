/// @file moving_areas.hh
/// @brief Finding the pictures that play on screen, and the text that holds
/// still over them (spec 067 US3, research R5).
///
/// A video changes in most frames; reading it again and again would cost more
/// than anything else the cache does and find nothing, since the picture is
/// never the text. What does hold still while the picture moves around it is
/// a subtitle. So a moving area is left alone, except for the parts of it
/// that stay unchanged for a moment: those are read as overlays.
#pragma once

#include "screen_text/tile_grid.hh"

#include <chrono>
#include <cstdint>
#include <vector>

namespace Kaiwa::ScreenText
{

/// A tile changing in at least this share of the frames seen over the window
/// is part of a moving picture [H].
constexpr double kMovingShare = 0.6;

/// A moving area is at least this big, in desktop units, or it is not one [H].
constexpr int32_t kMovingMinWidth = 160;
constexpr int32_t kMovingMinHeight = 90;

/// A moving tile whose own pixels hold still this many frames is a caption
/// over the picture: 300 ms at ten frames a second [H].
constexpr int32_t kOverlayFrames = 3;

/// A tile's caption is handed out again no sooner than this many frames after
/// the last time, whatever the picture behind it does: one second [H].
constexpr int32_t kOverlayReissueFrames = 10;

/// A caption's tiles are joined across gaps this wide (the spaces between
/// glyphs hold little ink) so a line is read whole, not in fragments [H].
constexpr int32_t kOverlayJoinColumns = 2;
constexpr int32_t kOverlayJoinRows = 1;

/// The same caption is not read again within this many frames [H].
constexpr int32_t kOverlaySameFrames = 20;

/// A caption is a line or two: a still group taller than this is a panel of
/// the picture, not text to read again and again [H].
constexpr int32_t kOverlayMaxHeight = 4 * kTile;

/// Frames to see before judging: one second at ten frames a second [H].
constexpr int32_t kMovingMinFrames = 10;

class MovingAreas
{
  public:
    using Clock = std::chrono::steady_clock;

    /// A part of a moving area that stays unchanged this long is an overlay [H].
    static constexpr std::chrono::milliseconds kOverlayStill{300};

    /// A moving area with nothing changing for this long has stopped (the video
    /// paused) and is ordinary screen again [H].
    static constexpr std::chrono::milliseconds kPausedAfter{2000};

    struct Area
    {
        Rect bounds;
        std::vector<int32_t> tiles; ///< the tiles that move
        Clock::time_point since{};
    };

    /// What changed since the last update.
    struct Change
    {
        std::vector<Rect> started;  ///< became moving: forget its lines, stop reading it
        std::vector<Rect> stopped;  ///< stopped moving: read it whole once
        std::vector<Rect> overlays; ///< still overlays to read now
    };

    /// Called after each TileGrid update, and on idle ticks too: a paused
    /// video sends no frames, and its stopping is noticed by the clock.
    Change update(const TileGrid &grid, Clock::time_point now);

    /// Whether the tile moves, so changes in it make no jobs.
    bool moving(int32_t tile) const;

    const std::vector<Area> &areas() const
    {
        return m_areas;
    }

    /// Forgets everything (the monitor changed).
    void clear();

  private:
    std::vector<Area> m_areas;
    std::vector<bool> m_moving;                     ///< per tile
    std::vector<Clock::time_point> m_overlayReadAt; ///< per tile: when it was last handed out as an overlay
    std::vector<int32_t> m_runHandedOut;            ///< per tile: the still run last handed out
    std::vector<int32_t> m_handedAtFrame;           ///< per tile: the frame it was last handed out in
    struct Handed
    {
        Rect rect;
        int32_t frame = 0;
    };
    std::vector<Handed> m_recent; ///< overlays handed out lately, to not hand the same one out again
    int32_t m_tiles = 0;
};

} // namespace Kaiwa::ScreenText
