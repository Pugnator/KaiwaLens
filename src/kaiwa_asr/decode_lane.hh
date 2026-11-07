#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>

namespace KaiwaAsr
{
/// One model decode at a time. A final invalidates unfinished work before
/// waiting for its turn; a partial checks again after acquiring that turn.
class DecodeLane
{
  public:
    uint64_t generation() const
    {
        return generation_.load();
    }
    void invalidate()
    {
        ++generation_;
    }
    std::unique_lock<std::mutex> enter(std::optional<uint64_t> expected = {})
    {
        std::unique_lock lock(mutex_);
        if (expected && *expected != generation())
        {
            lock.unlock();
        }
        return lock;
    }

  private:
    std::mutex mutex_;
    std::atomic<uint64_t> generation_{0};
};
} // namespace KaiwaAsr
