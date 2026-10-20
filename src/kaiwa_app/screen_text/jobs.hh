/// @file jobs.hh
/// @brief Rectangles waiting to be read, and in what order (spec 067,
/// data-model Job, research R4).
#pragma once

#include "screen_text/rect_ops.hh"
#include "screen_text/text_cache.hh"

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

namespace Kaiwa::ScreenText
{

/// One line of text is about this tall; jobs grow and merge by it [H].
constexpr int32_t kLineHeight = 32;

enum class JobReason : uint8_t
{
    Damage,
    Overlay,
    Lookup,         ///< a lookup landed on stale or unread text
    MonitorEntered, ///< the pointer crossed to this monitor
    Resumed,        ///< unlock: what happened while locked is unknown
};

enum class JobState : uint8_t
{
    Waiting,
    Reading,
    Done,
    Dropped
};

struct Job
{
    uint64_t id = 0;
    Rect rect;
    JobReason reason = JobReason::Damage;
    std::chrono::steady_clock::time_point dueAt{};
    uint64_t submittedFrame = 0;
    JobState state = JobState::Waiting;
    bool grown = false; ///< already grew once for a box touching its edge
};

class JobQueue
{
  public:
    using Clock = std::chrono::steady_clock;

    /// Queues the reading of @p changed (tiles that changed, as one
    /// rectangle each). Each grows to the whole lines it touches in
    /// @p cache plus one line height, and merges with a waiting job closer
    /// than one line height. The job is due once nothing under it has
    /// changed for @p still.
    void addDamage(const std::vector<Rect> &changed, const TextCache &cache, const Rect &monitor, Clock::time_point now,
                   std::chrono::milliseconds still);

    /// Queues @p rect as is (a lookup, a whole monitor, an overlay).
    uint64_t add(const Rect &rect, JobReason reason, Clock::time_point dueAt);

    /// The next job that is due: a lookup first, then the one nearest
    /// @p pointer. Marks it reading and records @p frame as the frame it is
    /// cropped from.
    std::optional<Job> take(Point pointer, Clock::time_point now, uint64_t frame);

    /// Something changed under @p changed in a later frame. A job reading
    /// there is dropped and requeued, one waiting there is made to settle
    /// again. Returns how many were dropped.
    int32_t noteChange(const Rect &changed, Clock::time_point now, std::chrono::milliseconds still);

    /// The engine finished @p id. False when it was dropped meanwhile: its
    /// result is to be discarded.
    bool finish(uint64_t id);

    /// A detected box touching an edge of the job that is not an edge of the
    /// monitor means the line goes on: grow that side by one line height,
    /// once. Returns the new rectangle to read again, or nullopt.
    std::optional<Rect> regrow(uint64_t id, const Rect &box, const Rect &monitor);

    /// The job with this id, finished or not, until the next take() sweeps it.
    const Job *find(uint64_t id) const;

    /// Withdraws the waiting damage jobs over @p area (it became a moving
    /// picture, which is not read). Returns how many.
    int32_t withdrawWithin(const Rect &area);

    /// Withdraws everything (monitor change, stop).
    void clear();

    std::size_t waiting() const;
    const std::vector<Job> &jobs() const
    {
        return m_jobs;
    }

  private:
    std::vector<Job> m_jobs;
    uint64_t m_nextId = 1;
};

} // namespace Kaiwa::ScreenText
