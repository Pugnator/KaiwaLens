#pragma once

#include <cstddef>
#include <limits>
#include <optional>

namespace Kaiwa::Bench
{
/// The manager's one running read and one replaceable pending frame, on a
/// simulated clock. The service time is measured separately by the benchmark.
class SerialReads
{
  public:
    struct Read
    {
        std::size_t frame;
        double captured;
        double completed;
    };
    explicit SerialReads(double seconds) : seconds_(seconds)
    {
    }
    void submit(std::size_t frame, double now)
    {
        if (active_)
        {
            pending_ = Read{frame, now, 0};
        }
        else
        {
            active_ = Read{frame, now, now + seconds_};
        }
    }
    double nextCompletion() const
    {
        return active_ ? active_->completed : std::numeric_limits<double>::infinity();
    }
    Read complete()
    {
        const Read done = *active_;
        active_ = pending_;
        pending_.reset();
        if (active_)
        {
            active_->completed = done.completed + seconds_;
        }
        return done;
    }

  private:
    double seconds_;
    std::optional<Read> active_, pending_;
};
} // namespace Kaiwa::Bench
