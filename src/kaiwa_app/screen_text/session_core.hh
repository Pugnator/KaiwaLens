/// @file session_core.hh
/// @brief What the screen text cache does with each frame, apart from the
/// threads, the stream and the recogniser (spec 067 T016, research R4).
///
/// Frames in, reads out, results back in: the driver (session.cc) owns the
/// stream loop and the recogniser lane and calls this. Keeping the decisions
/// here means synthetic frames can prove them.
#pragma once

#include "screen_text/jobs.hh"
#include "screen_text/moving_areas.hh"
#include "screen_text/text_cache.hh"
#include "screen_text/tile_grid.hh"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kaiwa::OCR
{
struct OCRTextResult;
}

namespace Kaiwa::ScreenText
{

/// One read to hand to the recogniser: a crop of the frame the job was cut
/// from, BGRA, with its place on the desktop.
struct Read
{
    uint64_t jobId = 0;
    JobReason reason = JobReason::Damage;
    Platform::Image crop; ///< originX/Y: desktop coordinates of its first pixel
    std::chrono::steady_clock::time_point waitedSince{};
};

/// What the engine reported for a read, for the log (R12): numbers only.
struct ReadStats
{
    double readMs = 0.0;
    bool detOnGpu = false;
    bool recOnGpu = false;
};

class SessionCore
{
  public:
    using Clock = std::chrono::steady_clock;

    /// @p still: how long a tile must stay unchanged before its job is read.
    explicit SessionCore(std::chrono::milliseconds still = std::chrono::milliseconds(100)) : m_still(still)
    {
    }

    /// A frame from the stream. @p pointer is where the pointer is.
    void onFrame(Platform::ScreenStream::Frame frame, Clock::time_point now);

    /// The next job that is due, cropped from the newest frame: a lookup
    /// first, then the one nearest @p pointer.
    std::optional<Read> nextRead(Point pointer, Clock::time_point now);

    /// Called on ticks without a frame too: a paused video sends none, and
    /// its stopping, like a caption holding still, is noticed by the clock.
    void tick(Clock::time_point now);

    /// A read finished. The lines arrive in desktop units. A job that saw a
    /// change meanwhile is dropped and its result discarded. Returns whether
    /// the lines were kept.
    bool onResult(uint64_t jobId, std::vector<CacheLine> lines, const ReadStats &stats, Clock::time_point now);

    /// Converts a recogniser result for a crop that started at desktop
    /// (originX, originY) with @p scale pixels per desktop unit. Keeps only
    /// the lines a capture of the crop would show (PopupText::judgeLines,
    /// FR-011): confident, Japanese, and not printed furigana while
    /// @p hidePrintedFurigana.
    static std::vector<CacheLine> linesFrom(const std::vector<Kaiwa::OCR::OCRTextResult> &items, double originX,
                                            double originY, double scale, Clock::time_point now,
                                            bool hidePrintedFurigana = true);

    /// Whether a capture of @p area can be answered from what is known: the
    /// area is on the monitor read, every part of it has been read (no read
    /// waiting or running over it, nothing stale in it) and there is text in
    /// it. Otherwise the capture reads the screen itself, as without the mode.
    bool canAnswer(const Rect &area) const;

    /// The learner asked for a word on text that is stale or unread: read a
    /// rectangle around @p p before anything else.
    void lookupAt(Point p, Clock::time_point now);

    /// Unlock: what happened while locked is unknown, so everything is read
    /// again (FR-015).
    void resume(Clock::time_point now);

    /// Whether captions holding still over a playing video are read. Off:
    /// the owner left subtitles on a playing video to Watch (decision log
    /// 013), so the picture is left alone whole. The replay bench turns it on
    /// to measure the caption reading that was tried (decision 004).
    void readCaptionsOverVideo(bool read)
    {
        m_readCaptions = read;
    }

    /// Whether the pointer is on a monitor the learner did not share (Wayland,
    /// contracts/interface.md): it is known, there are shared monitors, and it
    /// is on none of them. Unknown pointer or no list: false, nothing to say.
    static bool offSharedMonitors(std::optional<Point> pointer, const std::vector<Rect> &shared)
    {
        if (!pointer || shared.empty())
        {
            return false;
        }
        return std::none_of(shared.begin(), shared.end(), [&](const Rect &r) { return contains(r, *pointer); });
    }

    /// Tiles under KaiwaLens's own windows: never compared (R6).
    void setMasked(const std::vector<Rect> &areas)
    {
        m_own = areas;
        applyMask();
    }

    /// Watch's band while Watch runs (FR-021), and the lines Watch last
    /// accepted in it, in desktop units: the band is left out like
    /// KaiwaLens's own windows, what the cache read there is forgotten, and a
    /// lookup inside it answers from Watch's lines. Watch keeps reading it;
    /// neither mode stops the other. nullopt: Watch is off.
    void setWatchBand(std::optional<Rect> band, std::vector<CacheLine> lines);
    const std::optional<Rect> &watchBand() const
    {
        return m_band;
    }
    bool inWatchBand(Point p) const;

    /// The line a lookup at @p p answers from: Watch's inside its band, the
    /// cache's current line anywhere else; nullptr where neither has one.
    const CacheLine *answerLineAt(Point p) const;

    /// Lens Mode's marks, where the stream shows its window (spec 068 R2).
    void setPainted(const std::vector<Rect> &areas)
    {
        m_grid.setPainted(areas);
    }

    TextCache &cache()
    {
        return m_cache;
    }
    const TextCache &cache() const
    {
        return m_cache;
    }
    const TileGrid &grid() const
    {
        return m_grid;
    }
    const MovingAreas &movingAreas() const
    {
        return m_moving;
    }
    const JobQueue &jobs() const
    {
        return m_jobs;
    }
    Rect monitor() const
    {
        return m_grid.monitor();
    }
    bool hasFrame() const
    {
        return !m_frame.empty();
    }

    /// Frames, tiles compared, jobs read and dropped since the last call:
    /// the per-minute line of the log.
    struct Counters
    {
        int64_t frames = 0;
        int64_t tilesChanged = 0;
        int64_t jobsRead = 0;
        int64_t jobsDropped = 0;
        double readMs = 0.0;
    };
    Counters takeCounters();

  private:
    void readEverything(Clock::time_point now, JobReason why);
    void applyMoving(Clock::time_point now);
    /// The grid's mask: KaiwaLens's own windows, and Watch's band while it runs.
    void applyMask();

    bool m_readCaptions = false;
    std::vector<Rect> m_own;
    std::optional<Rect> m_band;
    std::vector<CacheLine> m_bandLines;

    std::chrono::milliseconds m_still;
    TileGrid m_grid;
    TextCache m_cache;
    JobQueue m_jobs;
    MovingAreas m_moving;
    Platform::Image m_frame;
    uint64_t m_sequence = 0;
    Rect m_monitor;
    Counters m_counters;
};

} // namespace Kaiwa::ScreenText
